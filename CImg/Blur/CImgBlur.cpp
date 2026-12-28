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
 * OFX CImgBlur and CImgLaplacian plugins.
 */

#include <memory>
#include <cmath>
#include <cstring>
#include <climits>
#include <limits>
#include <cfloat> // DBL_MAX
#include <algorithm>
#include <utility>
#include <new> // std::bad_alloc
#include <vector>
#include <cstddef> // std::ptrdiff_t, std::size_t
#include <optional>
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#include <windows.h>
#endif
//#include <iostream>

#include "ofxsProcessing.H"
#include "ofxsMaskMix.h"
#include "ofxsMacros.h"
#include "ofxsCoords.h"
#include "ofxsCopier.h"
#include "ofxsLut.h"
#include "ofxsNonFinite.h" // MergeImages2D::MergeLimit, roundFromDouble
#include "ofxsParamHelpers.h"
#include "ofxsGPU.h"
#include "CImgBlurGPUParams.h"

#include "CImgFilter.h"
#include "CImgMorpho.h"

#if cimg_version < 161
#error "This plugin requires CImg 1.6.1, please upgrade CImg."
#endif

using namespace OFX;

OFXS_GPU_DECLARE_KERNELS(CImgBlurKernels) // CImgBlurKernels.h, embedded by supportext_gpu_kernels()

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName          "BlurCImg"
#define kPluginGrouping      "Filter"
#define kPluginDescription \
    "Blur input stream or compute derivatives.\n" \
    "The blur filter can be a FIR Gaussian, a quasi-Gaussian, a Gaussian, a box, a triangle or a quadratic filter.\n" \
    "\n" \
    "With the default Border Conditions (Black), the Source is taken as black and transparent outside its region of definition, so the blur fades the image edges towards black; Nearest repeats the edge pixels instead.\n" \
    "\n" \
    "The default filter (from version 5) is the FIR Gaussian, a FIR (finite impulse response) filter that crops the Gaussian impulse response [1] at 1.5 times the size, as most compositing software do; its size is the full width at half maximum. The Gaussian filter is implemented as an IIR (infinite impulse response) filter [2][3], the default before version 5: when blurring a white dot on black background, it gives a slightly lower peak and very small values very far away from the dot. The quasi-Gaussian filter is also IIR.\n" \
    "\n" \
    "A very common process in compositing to expand colors on the edge of a matte is to use the premult-blur-unpremult combination [4][5]. The very small values produced by the IIR Gaussian filter produce undesirable artifacts after unpremult. For this process, the FIR quadratic filter (or the faster triangle or box filters) should be preferred over the IIR Gaussian filter.\n" \
    "\n" \
    "References:\n" \
    "[1] https://en.wikipedia.org/wiki/Gaussian_filter\n" \
    "[2] I.T. Young, L.J. van Vliet, M. van Ginkel, Recursive Gabor filtering. IEEE Trans. Sig. Proc., vol. 50, pp. 2799-2805, 2002. (this is an improvement over Young-Van Vliet, Sig. Proc. 44, 1995)\n" \
    "[3] B. Triggs and M. Sdika. Boundary conditions for Young-van Vliet recursive filtering. IEEE Trans. Signal Processing, vol. 54, pp. 2365-2367, 2006.\n" \
    "[4] F. Brandstätter, Expand Edges or how to get rid of outlines. http://franzbrandstaetter.com/?p=452\n" \
    "[5] R. Frazer, Colour Smear. http://richardfrazer.com/tools-tutorials/colour-smear-for-nuke/\n" \
    "\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameLaplacian          "LaplacianCImg"
#define kPluginDescriptionLaplacian \
    "Blur input stream, and subtract the result from the input image. This is not a mathematically correct Laplacian (which would be the sum of second derivatives over X and Y).\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameSharpen          "SharpenCImg"
#define kPluginDescriptionSharpen \
    "Sharpen the input stream by enhancing its Laplacian.\n" \
    "The effects adds the Laplacian (as computed by the Laplacian plugin) times the 'Amount' parameter to the input stream.\n" \
    "From version 5, the magnitude of the Laplacian is first reduced by 'Minimum' (smaller values are ignored) and clamped to 'Maximum'.\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameSoften          "SoftenCImg"
#define kPluginDescriptionSoften \
    "Soften the input stream by reducing its Laplacian.\n" \
    "The effects subtracts the Laplacian (as computed by the Laplacian plugin) times the 'Amount' parameter from the input stream.\n" \
    "From version 5, the magnitude of the Laplacian is first reduced by 'Minimum' (smaller values are ignored) and clamped to 'Maximum'.\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameChromaBlur          "ChromaBlurCImg"
#define kPluginDescriptionChromaBlur \
    "Blur the chrominance of an input stream. Smoothing is done on the x and y components in the CIE xyY color space. " \
    "Used to prep strongly compressed and chroma subsampled footage for keying.\n" \
    "The blur filter can be a quasi-Gaussian, a Gaussian, a box, a triangle or a quadratic filter.\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameBloom          "BloomCImg"
#define kPluginDescriptionBloom \
    "Apply a Bloom filter (Kawase 2004) that sums multiple blur filters of different radii,\n" \
    "resulting in a larger but sharper glare than a simple blur.\n" \
    "It is similar to applying 'Count' separate Blur filters to the same input image with sizes 'Size', 'Size'*'Ratio', 'Size'*'Ratio'^2, etc., and averaging the results.\n" \
    "The blur radii follow a geometric progression (of common ratio 2 in the original implementation, " \
    "bloomRatio in this implementation), and a total of bloomCount blur kernels are summed up (bloomCount=5 " \
    "in the original implementation, and the kernels are Gaussian).\n" \
    "The blur filter can be a quasi-Gaussian, a Gaussian, a box, a triangle or a quadratic filter.\n" \
    "Ref.: Masaki Kawase, \"Practical Implementation of High Dynamic Range Rendering\", GDC 2004.\n" \
    "Uses the 'vanvliet' and 'deriche' functions from the CImg library.\n" \
    "CImg is a free, open-source library distributed under the CeCILL-C " \
    "(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
    "It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameErodeBlur          "ErodeBlurCImg"
// version 4
#define kPluginDescriptionErodeBlurV4 \
"Performs an operation that looks like an erosion or a dilation by smoothing the image and then remapping the values of the result.\n" \
"The image is first smoothed by a triangle filter of width 2*abs(size).\n" \
"Now suppose the image is a 0-1 step edge (I=0 for x less than 0, I=1 for x greater than 0). The intensities are linearly remapped so that the value at x=size-0.5 is mapped to 0 and the value at x=size+0.5 is mapped to 1.\n" \
"This process usually works well for mask images (i.e. images which are either 0 or 1), but may give strange results on images with real intensities, where another Erode filter has to be used.\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."
// version 5 (#433)
#define kPluginDescriptionErodeBlur \
"Erodes (positive Size) or dilates (negative Size) a mask by blurring it, then remapping the blurred values linearly from two thresholds to 0 and 1, and clamping them to [0,1].\n" \
"The blur is a Gaussian whose full width at half maximum, along each axis, is r+max(r,1) pixels, where r is the size along that axis in pixels (x: the size divided by the pixel aspect ratio), so twice the size from 1 pixel on; outside the image, the nearest pixel is repeated. Above a width of about Quality pixels, the blur is computed on a reduced image (see Quality). When the x and y sizes have different signs, only the larger one (in pixels; x if they are equal) is applied. An axis of size 0 is not blurred. The two thresholds depend on the geometric mean of the x and y sizes (on the other size alone when one of them is 0), and on Blur: a size below 1 pixel gives a partial erosion or dilation of the edge pixels, and with a Blur of 1 the blurred value of the original edge (0.5) is mapped to 0 (erosion) or 1 (dilation) from a size of 1 pixel on. Sizes of 0, 0 leave the image unchanged.\n" \
"This works best on mask images (with values 0 or 1). On images with intermediate values, ErodeCImg or FilterErodeCImg may be better.\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameEdgeExtend          "EdgeExtendCImg"
#define kPluginDescriptionEdgeExtend \
"Fill a matte (i.e. a non-opaque color image with an alpha channel) by extending the edges of the matte. This effect does nothing on an opaque image.\n" \
"If the input matte comes from a keyer, the alpha channel of the matte should be first eroded by a small amount to remove pixels containing mixed foreground/background colors. If not, these mixed colors may be extended instead of the pure foreground colors.\n" \
"The filling process works by iteratively blurring the image, and merging the non-blurred image over the image to get to the next iteration. There are exactly 'Slices' such operations. The blur size at each iteration is linearly increasing.\n" \
"'Size' is thus the total size of the edge extension, and 'Slices' is an indicator of the precision: the more slices there are, the sharper is the final image near the original edges.\n" \
"Optionally, the image can be multiplied by the alpha channel on input (premultiplied), and divided by the alpha channel on output (unpremultiplied), so that if RGB contain an image and Alpha contains a mask, the output is an image where the RGB is smeared from the non-zero areas of the mask to the zero areas of the same mask.\n" \
"To get the classical single unpremult-blur-premult, use 'Slices'=1 and set the size to the size of the blur kernel. However, near the mask borders, a frontier can be seen between the non-blurred area (this inside of the mask) and the blurred area. Using more blur sizes will give a much smoother transition.\n" \
"The idea for the builtup blurs to expand RGB comes from Frank Rueter's EdgeExtend effect (except the blurs were merged from the smallest to the largest, and here it is done the other way round), with suggestions by Lucas Pfaff.\n" \
"This is not the built-in EdgeExtend node of other compositing applications, which has different controls.\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."

#define kPluginNameEdgeDetect          "EdgeDetectCImg"
#define kPluginDescriptionEdgeDetectIntro \
"Perform edge detection by computing the image gradient magnitude. Optionally, edge detection can be preceded by blurring, and followed by erosion (or dilation, with a negative Erode Size) and non-maxima suppression. Edges weaker than the Threshold are set to 0; in most cases, EdgeDetect is followed by a Grade node to extract the proper edges and generate a mask from these.\n" \
"\n"
#define kPluginDescriptionEdgeDetectMultiChannel \
"For color or multi-channel images, several edge detection algorithms are proposed to combine the gradients computed in each channel:\n" \
"- Separate: the gradient magnitude is computed in each channel separately, and the output is a color edge image.\n" \
"- RMS: the RMS of per-channel gradients magnitudes is computed.\n" \
"- Max: the maximum per-channel gradient magnitude is computed.\n" \
"- Tensor: the tensor gradient norm [1].\n"
#define kPluginDescriptionEdgeDetectEnd \
"\n" \
"References:\n" \
"- [1] Silvano Di Zenzo, A note on the gradient of a multi-image, CVGIP 33, 116-125 (1986). http://people.csail.mit.edu/tieu/notebook/imageproc/dizenzo86.pdf\n" \
"\n" \
"CImg is a free, open-source library distributed under the CeCILL-C " \
"(close to the GNU LGPL) or CeCILL (compatible with the GNU GPL) licenses. " \
"It can be used in commercial applications (see http://cimg.eu)."
// version 4
#define kPluginDescriptionEdgeDetectV4 \
    kPluginDescriptionEdgeDetectIntro \
    kPluginDescriptionEdgeDetectMultiChannel \
    kPluginDescriptionEdgeDetectEnd
// version 5: the Alpha output and the Sum multi-channel operation (#314)
#define kPluginDescriptionEdgeDetect \
    kPluginDescriptionEdgeDetectIntro \
"By default, one edge matte, computed from the processed channels, is written into alpha, and R, G and B are kept (Output). The edges can also replace the processed channels.\n" \
"\n" \
    kPluginDescriptionEdgeDetectMultiChannel \
"- Sum: the sum, over the channels, of the absolute values of the horizontal and vertical gradients (the default).\n" \
"With the Alpha output and Separate, the matte is the sum of the per-channel gradient magnitudes.\n" \
    kPluginDescriptionEdgeDetectEnd

#define kPluginNameEdgeDetectWrapper          "EdgeDetectWrapperCImg"
#define kPluginDescriptionEdgeDetectWrapper \
"Perform edge detection as EdgeDetectCImg does, with a blur before it and an erosion or a dilation after it.\n" \
"\n" \
"- The image is first blurred by Blur Size, as BlurCImg blurs it with its FIR Gaussian filter (the nearest pixel repeated outside the image): above a size of Blur Quality pixels, the blur is computed on a reduced image.\n" \
"- The edges are then detected as EdgeDetectCImg detects them, with the same detectors and multi-channel operations, followed by the optional non-maxima suppression. The edges weaker than the Threshold are set to 0.\n" \
"- Last, Erode Size erodes (positive) or dilates (negative) the edges, as ErodeBlurCImg does with Blur 0 and Quality 15: its output is clamped to [0,1]. An Erode Size of 0 leaves the edges unchanged.\n" \
"With the Quasi-Gaussian, Gaussian, Box, Triangle and Quadratic detectors, which compute the gradient with their own derivative filter, Blur Size is the size of that filter, as in EdgeDetectCImg, and Blur Quality is not used.\n" \
"\n" \
"By default, one edge matte, computed from the processed channels, is written into alpha, and R, G and B are kept (Output). The edges can also replace the processed channels.\n" \
"\n" \
    kPluginDescriptionEdgeDetectMultiChannel \
"- Sum: the sum, over the channels, of the absolute values of the horizontal and vertical gradients (the default).\n" \
"With the Alpha output and Separate, the matte is the sum of the per-channel gradient magnitudes.\n" \
    kPluginDescriptionEdgeDetectEnd

#define kPluginIdentifier    "net.sf.cimg.CImgBlur"
#define kPluginIdentifierLaplacian    "net.sf.cimg.CImgLaplacian"
#define kPluginIdentifierSharpen    "net.sf.cimg.CImgSharpen"
#define kPluginIdentifierSoften    "net.sf.cimg.CImgSoften"
#define kPluginIdentifierChromaBlur    "net.sf.cimg.CImgChromaBlur"
#define kPluginIdentifierBloom    "net.sf.cimg.CImgBloom"
#define kPluginIdentifierErodeBlur    "eu.cimg.ErodeBlur"
#define kPluginIdentifierEdgeExtend    "eu.cimg.EdgeExtend"
#define kPluginIdentifierEdgeDetect    "eu.cimg.EdgeDetect"
#define kPluginIdentifierEdgeDetectWrapper    "eu.cimg.EdgeDetectWrapper"

// History:
// version 1.0: initial version
// version 2.0: size now has two dimensions
// version 3.0: use kNatronOfxParamProcess* parameters
// version 3.1 (Blur, Laplacian, ChromaBlur, Bloom; kept for backward compatibility): NaN/inf-safe premultiply
//              (SupportExt #73, #79); Blur, Bloom: not an identity when the Alpha Threshold changes the alpha (#324)
// version 4.0: blur all channels, including alpha, by default; cropToFormat parameter on Natron
// version 4.1: NaN/inf-safe premultiply (SupportExt #73, #79), except EdgeExtend (no premult parameter);
//              Blur, Bloom, ErodeBlur: not an identity when the Alpha Threshold changes the alpha, or when
//              ErodeBlur remaps or clamps the values (#324); EdgeExtend: not an identity with a small size (#337)
// version 5.0 (Blur, Laplacian, Sharpen, Soften; version 4 kept): FIR Gaussian filter, the default (#312);
//              Sharpen, Soften: Minimum and Maximum parameters, defaults 0 and 1 (#313);
//              Quality parameter, default 15 (the FIR Gaussian, Box, Triangle and Quadratic blurs on a
//              reduced image, as ErodeBlur 5; Laplacian, Sharpen, Soften since #793); Box, Triangle and
//              Quadratic sampled at the pixels (#543); Laplacian: a Size of 0 leaves the image unchanged
//              (version 4: black)
// version 5.1 (Blur): the sampled Quadratic blurs from a size of 2/3, where it starts to reach the next pixel,
//              instead of jumping from the identity to a visible blur at a size of 1 (Laplacian, Sharpen and
//              Soften 5.0 share that code)
// version 4.1 (EdgeDetect, kept for backward compatibility): also Prewitt filter and Threshold
//              parameter, default 0 (#314, #406)
// version 5.0 (EdgeDetect): fix the gradient direction in RMS multichannel mode; NaN/inf-safe premultiply
//              (SupportExt #73, #79); Prewitt filter and Threshold parameter (#314, #406);
//              Output parameter: one edge matte in alpha, the default (#314); Sum multichannel
//              operation, the default (#314); Sobel filter by default; Sobel and Prewitt kernels
//              not normalized, unless Normalize is checked (#314); no RoD expansion with the Alpha output (#314)
// version 5.0 (ErodeBlur; version 4 kept): a FIR Gaussian blur of width r+max(r,1) per axis, the nearest pixel
//              repeated outside the image, other thresholds, no change at size 0 (#433)
// version 4.1 (ErodeBlur, kept for backward compatibility): also, when the two thresholds are equal (e.g. Size
//              -0.25 with Blur 3), the values equal to them are kept instead of becoming NaN (#497)
// all versions not in Natron 2.5 (3.1, 4.1, 5.0): a Filter, Colorspace, Multichannel Operation or Output value
//              that is not an option (a corrupt project) fails the render with an error (#499)
// EdgeDetectWrapper version 1.0: EdgeDetect 5 between a pre-blur (Blur 5's FIR Gaussian, with Blur Quality)
//              and a post-erosion (ErodeBlur 5's, Blur 0, Quality 15), the threshold before the erosion (#598)
// #271, in the current minor versions: a Fringe checkbox on the mask of the plug-ins with a Mask input
//      (off by default) applies the effect only at the edge of the mask
// #271, in the current minor versions: an Invert checkbox next to (Un)premult, where there is one
//      (off by default), divides and re-multiplies by 1 - alpha
// #578, in the current minor versions (3.1, 4.1, 5.x): Size ranges over -1000..1000, a negative Size
//      being its magnitude; in Blur 5 and ErodeBlur 5, Quality has no hard range; in ErodeBlur 5, Blur
//      has none; in EdgeDetect 5, Threshold has no maximum; EdgeDetectWrapper 1 (not released, in place):
//      no hard range for Threshold, Blur Size over -1000..1000 (a negative size its magnitude), and none
//      for Blur Quality
// #690, in place (Blur 5, ErodeBlur 5 and EdgeDetectWrapper 1 are not released): the reduced blur (a size above
//      the Quality) no longer turns an infinite value into NaN at the block centres of an odd reduction factor
// #690, in the current minor versions (EdgeDetect 4.1 and 5.0, EdgeDetectWrapper 1): the Simple, Sobel, Rotation
//      Invariant and Prewitt gradients are computed in double, so that two values near FLT_MAX no longer make a NaN
//      (or, with a fused multiply-add, an infinite or huge gradient) where the gradient is 0
// #753, in the current minor versions (EdgeDetect 4.1 and 5.0, EdgeDetectWrapper 1): where infinities cancel in the
//      Simple, Sobel, Rotation Invariant and Prewitt gradients (inf - inf, e.g. inside the infinite plateau that a
//      blur makes of an infinite pixel), the gradient is their limit, 0 or +-inf, instead of NaN; the Tensor
//      operation gives an infinite edge for an infinite gradient (it was NaN)
// #707, in place (EdgeDetectWrapper 1 is not released): Threshold is at least 0, as EdgeDetect's
// #862, in the current minor versions (EdgeDetect 4.1 and 5.0, not released): the Erode Size gives NaN where its
//      structuring element has a NaN, whatever the render window (CImgMorpho.h; CImg's erode() and dilate() gave a
//      NaN result that depended on where the NaN fell in the tile), and the ends of a line of radius + 2 pixels get
//      the minimum or maximum over their element, not over the whole line
// in the current minor versions (ChromaBlur 3.1, 4.1 and 5.0, not released): an infinite colour (from Unpremult by a
//      tiny alpha) has the chromaticity of the finite colours along its ray, the limit of the ratio, where it was NaN,
//      which the blur spread to its finite neighbours; a pixel of infinite luminance gets the colour of the limit along
//      the ray of its blurred chromaticity, where the ratio X:Y:Z was lost (NaN or the same infinity in every
//      channel). Where the infinite parts of X + Y + Z nearly cancel (0.5, -inf, inf: green and blue weigh 1.1919
//      and 1.2029 in the sum), the chromaticity is their large but finite limit, (-16.1, -58.5) there, the
//      chromaticity of the finite colours along that ray. Finite colours render as before, except where X + Y + Z or
//      Y / y overflows the float range, which now get their true values (they were a zero chromaticity, or +-inf and
//      NaN).
// #678, in the current minor version (EdgeExtend 4.1, not released): Unpremult Result divides by every alpha above
//      0, also those at most FLT_EPSILON, which it left undivided (black where the blurred alpha drops to about 1e-8
//      before it reaches 0)
// version 5.0 (ChromaBlur, Bloom, EdgeExtend; version 4 kept, #557): the weight of the mask (after Invert Mask and
//              Fringe) times Mix is clamped to [0, 1], as in the reference host: a mask outside [0, 1] no longer
//              extrapolates the effect (version 4 keeps the raw mask)
// in place (version 5 of Blur, Laplacian, Sharpen, Soften, ChromaBlur, Bloom, ErodeBlur and EdgeDetect, and
//      EdgeDetectWrapper 1, are not released; openfx-supportext#414): with (Un)premult checked, the colour is divided
//      by the input alpha only where it is in (0, 1) and multiplied back by that alpha (black where it is 0 or less,
//      processed as it is where it is 1 or more), and the alpha is left unchanged (A is then disabled, except with
//      EdgeDetect's Alpha output, which ignores (Un)premult)
// in the current minor versions (Blur 3.1, 4.1 and 5.1, Bloom 3.1, 4.1 and 5.0, EdgeExtend 4.1 and 5.0, EdgeDetect
//      4.1 and 5.0, ErodeBlur 5.0, EdgeDetectWrapper 1.0, none of them released): where the mask is 0 over whole
//      rows or columns of the render window (e.g. beyond the extent of the mask), the source is copied as it is
//      there, black outside its bounds, as wherever else the mask is 0; with the Nearest boundary, the copy repeated
//      the edge pixels of the source into the margin that Expand RoD adds, in bands that depended on the extent of
//      the mask and on the tiling (CImgFilter.h)
#define kPluginVersionMajorEdgeDetect 5
#define kPluginVersionMajorEdgeDetectWrapper 1 // a new plug-in
#define kPluginVersionMajorEdgeDetectWrapperInner 5 // the EdgeDetect version that EdgeDetectWrapper 1 runs: an
                                                    // EdgeDetect major bump leaves it there
#define kPluginVersionMajorErodeBlur 5
#define kPluginVersionMajorFIR 5 // Blur, Laplacian, Sharpen, Soften
#define kPluginVersionMinorFIR 0 // Laplacian, Sharpen, Soften
#define kPluginVersionMinorBlurFIR 1 // Blur
#define kPluginVersionMinorOld 1 // version 3, kept for backward compatibility
#define kPluginVersionMinorEdgeExtend 1 // version 4, kept for backward compatibility
#define kPluginVersionMajorChromaBlur 5
#define kPluginVersionMajorBloom 5
#define kPluginVersionMajorEdgeExtend 5
#define kPluginVersionMajor 4 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
// the first major version of each family whose mask weight (mask x Mix) is clamped to [0, 1] (#557; Blur, Laplacian,
// Sharpen, Soften, ErodeBlur and EdgeDetect 5 are not released and changed in place, ChromaBlur, Bloom and EdgeExtend
// got a new major version 5)
#define kVersionMaskClampFIR 5 // Blur, Laplacian, Sharpen, Soften
#define kVersionMaskClampErodeBlur 5
#define kVersionMaskClampEdgeDetect 5 // EdgeDetect, and EdgeDetectWrapper, which runs EdgeDetect 5
#define kVersionMaskClampChromaBlur 5
#define kVersionMaskClampBloom 5
#define kVersionMaskClampEdgeExtend 5
// the first major version of each family with the reference (un)premult rule (PremultRuleEnum::ePremultRuleReference,
// openfx-supportext#414): version 5 of every family, none of them released (changed in place); EdgeExtend has no
// (Un)premult
#define kVersionPremultReference 5
#define kPluginVersionMinor 1 // Increment this when you have fixed a bug or made it faster.
// In the comments below, "Blur version 5" means version 5 of the FIR family, Blur, Laplacian, Sharpen and Soften
// (hasFIRGaussian()); what only Blur has (the derivatives) is said so.

#define kSupportsComponentRemapping 1 // except for ChromaBlur
#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe
#if cimg_use_openmp!=0
#define kHostFrameThreading false
#else
#define kHostFrameThreading true
#endif
#define kSupportsRGBA true
#define kSupportsRGB true
#define kSupportsXY true // except for ChromaBlue
#define kSupportsAlpha true // except for ChromaBlue

#define kDefaultUnpremult false // Blur works on premultiplied RGBA by default

#define kParamSharpenSoftenAmount "amount"
#define kParamSharpenSoftenAmountLabel "Amount"
#define kParamSharpenAmountHint "Amount of sharpening to apply."
#define kParamSoftenAmountHint "Amount of softening to apply."

#define kParamSharpenSoftenMinimum "minimum"
#define kParamSharpenSoftenMinimumLabel "Minimum"
#define kParamSharpenSoftenMinimumHint "Differences between the image and its blurred version (the Laplacian) whose magnitude is below this value are ignored; the magnitude of the others is reduced by this value before it is multiplied by the Amount."
#define kParamSharpenSoftenMinimumDefault 0.
#define kParamSharpenSoftenMaximum "maximum"
#define kParamSharpenSoftenMaximumLabel "Maximum"
#define kParamSharpenSoftenMaximumHint "Largest magnitude of the difference (after the Minimum is subtracted) that is multiplied by the Amount: larger differences are clamped to this value."
#define kParamSharpenSoftenMaximumDefault 1.

#define kParamSize "size"
#define kParamSizeLabel "Size"
#define kParamSizeHint "Size (diameter) of the filter kernel, in pixel units (a negative size is its magnitude). The standard deviation of the corresponding Gaussian is size/2.4 (size/2.3548 for the FIR Gaussian, whose full width at half maximum is the size). No blur is applied if size < 0.24 (Gaussian and quasi-Gaussian), < 2/3 (FIR Gaussian), <= 1 (box, triangle and quadratic; <= 2/3 for the quadratic of Blur 5 without derivatives)."
#define kParamSizeDefault 0.
#define kParamSizeDefaultLaplacian 3.

#define kParamErodeSize "size"
#define kParamErodeSizeLabel "Size"
#define kParamErodeSizeHintV4 "How much to shrink the black and white mask, in pixels (can be negative to dilate)."
#define kParamErodeSizeHint "How much to shrink the black and white mask (positive) or to grow it (negative), in pixels, along x and y (x: divided by the pixel aspect ratio). When the two sizes have different signs, only the larger one (in pixels; x if they are equal) is applied, the other one being taken as 0. A size of 0 leaves that axis unblurred, and the thresholds then depend on the other size alone, instead of the geometric mean of the two: the result changes abruptly as one size reaches 0. A size below 1 pixel erodes or dilates the edge pixels partially; even a tiny size blurs the edge pixels slightly. 0, 0 leaves the image unchanged."

#define kParamErodeQuality "quality"
#define kParamErodeQualityLabel "Quality"
// the end of the Quality hint, the same for Blur and ErodeBlur
#define kParamQualityHintReduction "the blur is computed on the image reduced by the smallest integer factor that makes the blur no larger than Quality pixels, then enlarged by linear interpolation: lower values are faster and give a softer result, and 0 reduces as much as 1. At a reduced render scale, the factor comes from the scaled size."
#define kParamErodeQualityHint "Above a blur size of Quality pixels (about twice the Size), " kParamQualityHintReduction
#define kParamErodeQualityDefault 15
// Blur version 5: the same parameter, for the FIR Gaussian, Box, Triangle and Quadratic filters (Blur: without
// derivatives)
#define kParamFIRQualityHint "With the FIR Gaussian, Box, Triangle and Quadratic filters, above a size of Quality pixels, " kParamQualityHintReduction " The other filters ignore it."
#define kParamBlurQualityHint "With the FIR Gaussian, Box, Triangle and Quadratic filters, above a size of Quality pixels, " kParamQualityHintReduction " The other filters and the derivatives ignore it."
#define kParamBlurQualityDefault 15

#define kParamErodeBlur "blur"
#define kParamErodeBlurLabel "Blur"
#define kParamErodeBlurHintV4 "Blurs the result, for a soft edge instead of a hard one."
#define kParamErodeBlurHint "Softness of the edge of the result: 0 gives a sharp edge, 1 a soft edge that reaches the original edge (from a size of 1 pixel on), and larger values a softer one. Negative values sharpen the edge, down to a hard step; with a large Size, a negative Blur may then remove an eroded mask entirely."

#define kParamUniform "uniform"
#define kParamUniformLabel "Uniform"
#define kParamUniformHint "Apply the same amount of blur on X and Y."

#define kParamOrderX "orderX"
#define kParamOrderXLabel "X derivation order"
#define kParamOrderXHint "Derivation order in the X direction. (orderX=0,orderY=0) does smoothing, (orderX=1,orderY=0) computes the X component of the image gradient."

#define kParamOrderY "orderY"
#define kParamOrderYLabel "Y derivation order"
#define kParamOrderYHint "Derivation order in the Y direction. (orderX=0,orderY=0) does smoothing, (orderX=0,orderY=1) computes the X component of the image gradient."

#define kParamBloomRatio "bloomRatio"
#define kParamBloomRatioLabel "Ratio"
#define kParamBloomRatioHint "Ratio between successive kernel sizes of the bloom filter. A ratio of 1 gives no Bloom effect, just the original blur. A higher ratio gives a blur kernel with a heavier tail. The original implementation uses a value of 2."
#define kParamBloomRatioDefault 2.

#define kParamBloomCount "bloomCount"
#define kParamBloomCountLabel "Count"
#define kParamBloomCountHint "Number of blur kernels of the bloom filter. The original implementation uses a value of 5. Higher values give a wider of heavier tail (the size of the largest blur kernel is 2**bloomCount * size). A count of 1 is just the original blur."
#define kParamBloomCountDefault 5

#define kParamEdgeExtendPremult "edgeExtendPremult"
#define kParamEdgeExtendPremultLabel "Premult Source"
#define kParamEdgeExtendPremultHint "Premultiply the source image by its alpha channel before processing. Do not check if the source matte is already premultiplied"

#define kParamEdgeExtendSize "edgeExtendSize"
#define kParamEdgeExtendSizeLabel "Size"
#define kParamEdgeExtendSizeHint "Maximum blur kernel size applied in the ExtendSlices filter. Raise to extend the edges further."
#define kParamEdgeExtendSizeDefault 10

#define kParamEdgeExtendCount "edgeExtendSlices"
#define kParamEdgeExtendCountLabel "Slices"
#define kParamEdgeExtendCountHint "Number of blur kernels applied in the ExtendSlices filter. A count of 1 just merges the source image over the source image blurred by a kernel of size Size."
#define kParamEdgeExtendCountDefault 5

#define kParamEdgeExtendUnpremult "edgeExtendUnpremult"
#define kParamEdgeExtendUnpremultLabel "Unpremult Result"
#define kParamEdgeExtendUnpremultHint "Unpremultiply the result image by its alpha channel after processing."


#define kParamBoundary "boundary"
#define kParamBoundaryLabel "Border Conditions" //"Boundary Conditions"
#define kParamBoundaryHint "Specifies how pixel values are computed out of the image domain. This mostly affects values at the boundary of the image. If the image represents intensities, Nearest (Neumann) conditions should be used. If the image represents gradients or derivatives, Black (Dirichlet) boundary conditions should be used."
#define kParamBoundaryOptionDirichlet "Black", "Dirichlet boundary condition: pixel values out of the image domain are zero.", "black"
#define kParamBoundaryOptionNeumann "Nearest", "Neumann boundary condition: pixel values out of the image domain are those of the closest pixel location in the image domain.", "nearest"
#define kParamBoundaryOptionPeriodic "Periodic", "Image is considered to be periodic out of the image domain.", "periodic"
#define kParamBoundaryDefault eBoundaryDirichlet
#define kParamBoundaryDefaultLaplacian eBoundaryNeumann
#define kParamBoundaryDefaultBloom eBoundaryNeumann
#define kParamBoundaryDefaultEdgeExtend eBoundaryNeumann

enum BoundaryEnum
{
    eBoundaryDirichlet = 0,
    eBoundaryNeumann,
    //eBoundaryPeriodic,
};

#define kParamColorspace "colorspace"
#define kParamColorspaceLabel "Colorspace"
#define kParamColorspaceHint "Formula used to compute chrominance from RGB values."
#define kParamColorspaceOptionRec709 "Rec. 709", "Use Rec. 709 with D65 illuminant.", "rec709"
#define kParamColorspaceOptionRec2020 "Rec. 2020", "Use Rec. 2020 with D65 illuminant.", "rec2020"
#define kParamColorspaceOptionACESAP0 "ACES AP0", "Use ACES AP0 with ACES (approx. D60) illuminant.", "acesap0"
#define kParamColorspaceOptionACESAP1 "ACES AP1", "Use ACES AP1 with ACES (approx. D60) illuminant.", "acesap1"

enum ColorspaceEnum
{
    eColorspaceRec709,
    eColorspaceRec2020,
    eColorspaceACESAP0,
    eColorspaceACESAP1,
};

#define kParamFilter "filter"
#define kParamFilterLabel "Filter"
#define kParamFilterHint "Bluring filter. The quasi-Gaussian filter should be appropriate in most cases. The Gaussian filter is more isotropic (its impulse response has rotational symmetry), but slower."
// Blur version 5 (Blur: without derivatives)
#define kParamFilterHintSampledFilters "Box, Triangle and Quadratic are the continuous filters sampled at the pixels: Box of width the size (with partly covered end pixels), Triangle of half-width the size, Quadratic the quadratic B-spline of knot spacing the size."
#define kParamFilterHintBlurSampled kParamFilterHint " Without derivatives, " kParamFilterHintSampledFilters
#define kParamFilterHintFIRSampled kParamFilterHint " " kParamFilterHintSampledFilters
#define kParamFilterOptionQuasiGaussian "Quasi-Gaussian", "Quasi-Gaussian filter (0-order recursive Deriche filter, faster) - IIR (infinite support / impulsional response).", "quasigaussian"
#define kParamFilterOptionGaussian "Gaussian", "Gaussian filter (Van Vliet recursive Gaussian filter, more isotropic, slower) - IIR (infinite support / impulsional response).", "gaussian"
#define kParamFilterOptionBox "Box", "Box filter - FIR (finite support / impulsional response).", "box"
#define kParamFilterOptionTriangle "Triangle", "Triangle/tent filter - FIR (finite support / impulsional response).", "triangle"
#define kParamFilterOptionQuadratic "Quadratic", "Quadratic filter - FIR (finite support / impulsional response).", "quadratic"
#define kParamFilterOptionGaussianFIR "FIR Gaussian", "Gaussian filter sampled at the pixel centers, whose full width at half maximum is the size, cropped at 1.5*size - FIR (finite support / impulsional response).", "firgaussian"
#define kParamFilterDefault eFilterGaussian
#define kParamFilterDefaultFIR eFilterGaussianFIR // Blur, Laplacian, Sharpen, Soften version 5
#define kParamFilterDefaultBloom eFilterQuasiGaussian
#define kParamFilterDefaultEdgeExtend eFilterQuasiGaussian
enum FilterEnum
{
    eFilterQuasiGaussian = 0,
    eFilterGaussian,
    eFilterBox,
    eFilterTriangle,
    eFilterQuadratic,
    eFilterGaussianFIR, // Blur, Laplacian, Sharpen, Soften version 5 only
};

// the (quasi-)Gaussian filters, IIR or FIR
inline bool
filterIsGaussian(FilterEnum filter)
{
    return filter == eFilterQuasiGaussian || filter == eFilterGaussian || filter == eFilterGaussianFIR;
}

// an upper bound on the FIR Gaussian radius, so that the int arithmetic on it cannot overflow
constexpr int kFirGaussianMaxRadius = INT_MAX / 4;

// the radius (in pixels) of the FIR Gaussian of the given size: the kernel is cropped at 1.5*size
inline int
firGaussianRadius(double size)
{
    const double r = 1.5 * size;
    if ( !(r >= 1.) ) { // also false for NaN
        return 0;
    }

    return static_cast<int>( std::floor( (std::min)(r, static_cast<double>(kFirGaussianMaxRadius)) ) );
}

// the axis along which a separable filter is applied
enum class Axis
{
    eX,
    eY,
};

// The half kernel w(0..radius) of the FIR Gaussian: w(i) = 2^(-(2i/size)^2), normalized so that the
// full kernel w(-radius..radius) sums to 1. Its full width at half maximum is the size.
inline std::vector<double>
makeFirKernel(double size,
              int radius)
{
    std::vector<double> kernel(radius + 1);
    if (radius > 0) {
        double sum = 0.;
        for (int i = 0; i <= radius; ++i) {
            const double u = 2. * i / size;
            kernel[i] = std::pow(2., -u * u);
            sum += (i == 0) ? kernel[i] : 2. * kernel[i];
        }
        for (double& k : kernel) {
            k /= sum;
        }
    }

    return kernel;
}

// The lines of an image along an axis: line l, 0 <= l < count(), starts at start(l), and its n() samples
// are stride() apart (along y, the lines are the columns of each slice and channel). The offsets are
// std::ptrdiff_t: an image may have more than 2^31 samples, and long is 32-bit on Windows.
class ImageLines
{
public:
    ImageLines(cimg_library::CImg<cimgpix_t>& img,
               Axis axis)
        : _data( img.data() )
        , _axis(axis)
        , _w( img.width() )
        , _h( img.height() )
        , _dc( static_cast<std::ptrdiff_t>( img.depth() ) * img.spectrum() )
    {
    }

    std::ptrdiff_t n() const { return (_axis == Axis::eX) ? _w : _h; }

    std::ptrdiff_t stride() const { return (_axis == Axis::eX) ? 1 : _w; }

    std::ptrdiff_t count() const { return ( (_axis == Axis::eX) ? _h : _w ) * _dc; }

    cimgpix_t* start(std::ptrdiff_t l) const
    {
        return (_axis == Axis::eX) ? _data + l * _w : _data + (l % _w) + (l / _w) * _w * _h;
    }

private:
    cimgpix_t* _data;
    Axis _axis;
    std::ptrdiff_t _w;
    std::ptrdiff_t _h;
    std::ptrdiff_t _dc; // depth * spectrum
};

// Convolve the n samples c[0..n-1] (readable from c[-radius] to c[n-1+radius]) with the symmetric
// kernel, and write the result to p[0], p[stride], ...
inline void
filterLine(const double* c,
           std::ptrdiff_t n,
           const std::vector<double>& kernel,
           cimgpix_t* p,
           std::ptrdiff_t stride)
{
    const int radius = static_cast<int>(kernel.size()) - 1;
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        double v = kernel[0] * c[i];
        for (int k = 1; k <= radius; ++k) {
            v += kernel[k] * (c[i - k] + c[i + k]);
        }
        p[i * stride] = static_cast<cimgpix_t>(v);
    }
}

// The centered finite difference of order 1 or 2 of the n samples c[0..n-1] (readable from c[-1] to
// c[n]), written to p[0], p[stride], ...
inline void
differentiateLine(const double* c,
                  std::ptrdiff_t n,
                  int order,
                  cimgpix_t* p,
                  std::ptrdiff_t stride)
{
    for (std::ptrdiff_t i = 0; i < n; ++i) {
        const double v = (order == 1) ? (c[i + 1] - c[i - 1]) / 2. : c[i + 1] - 2. * c[i] + c[i - 1];
        p[i * stride] = static_cast<cimgpix_t>(v);
    }
}

// FIR Gaussian filter along one axis (see makeFirKernel), followed by `order` (0, 1 or 2) centered
// finite differences. Out of the image, the values are 0 (Dirichlet) or the nearest pixel (Neumann).
// The lines are processed in parallel (OpenMP, if enabled), by blocks: aborted() is called by the calling
// thread between two blocks, and the function returns false if it returned true (the image is then
// partly filtered).
template <typename Aborted>
bool
firGaussian(cimg_library::CImg<cimgpix_t>& img,
            double size,
            int order,
            Axis axis,
            bool neumann,
            Aborted aborted)
{
    const int radius = firGaussianRadius(size);
    if ( (radius == 0 && order == 0) || img.is_empty() ) {
        return true;
    }
    const std::vector<double> kernel = makeFirKernel(size, radius);
    const ImageLines imageLines(img, axis);
    const std::ptrdiff_t n = imageLines.n();
    const std::ptrdiff_t stride = imageLines.stride();
    const std::ptrdiff_t nLines = imageLines.count();
    const std::ptrdiff_t pad = (std::max)(radius, 1); // the derivatives need one sample on each side
    const std::ptrdiff_t block = 256; // lines between two calls to aborted()
#if defined(_OPENMP) && defined(cimg_use_openmp)
    const int nThreads = (std::max)(1, omp_get_max_threads());
#else
    const int nThreads = 1;
#endif
    // one line per thread, with `pad` samples on each side for the boundary values, allocated here:
    // an exception must not leave the parallel region
    std::vector<std::vector<double> > lines;
    try {
        lines.assign( nThreads, std::vector<double>(n + 2 * pad) );
    } catch (const std::bad_alloc&) {
        throw OFX::Exception::Suite(kOfxStatErrMemory);
    }
    for (std::ptrdiff_t l0 = 0; l0 < nLines; l0 += block) {
        if ( aborted() ) {
            return false;
        }
        const std::ptrdiff_t l1 = (std::min)(l0 + block, nLines);
        cimg_pragma_openmp(parallel num_threads(nThreads))
        {
#if defined(_OPENMP) && defined(cimg_use_openmp)
            std::vector<double>& line = lines[omp_get_thread_num()];
#else
            std::vector<double>& line = lines[0];
#endif
            cimg_pragma_openmp(for)
            for (std::ptrdiff_t l = l0; l < l1; ++l) {
                cimgpix_t* const p = imageLines.start(l);
                auto load = [&]() {
                    for (std::ptrdiff_t i = 0; i < n; ++i) {
                        line[pad + i] = p[i * stride];
                    }
                    const double left = neumann ? line[pad] : 0.;
                    const double right = neumann ? line[pad + n - 1] : 0.;
                    for (std::ptrdiff_t i = 0; i < pad; ++i) {
                        line[i] = left;
                        line[pad + n + i] = right;
                    }
                };
                const double* const c = line.data() + pad;
                load();
                if (radius > 0) {
                    filterLine(c, n, kernel, p, stride);
                }
                if (order > 0) {
                    if (radius > 0) {
                        load();
                    }
                    differentiateLine(c, n, order, p, stride);
                }
            }
        }
    }

    return true;
}

// The value Sharpen and Soften (version 5) multiply by the Amount: the difference d between the image
// and its blurred version, with its magnitude reduced by the minimum and clamped to the maximum.
inline double
sharpenSoftenDelta(double d,
                   double minimum,
                   double maximum)
{
    const double m = (std::min)( (std::max)(std::abs(d) - minimum, 0.), maximum );

    return (d < 0.) ? -m : m;
}

#define kParamEdgeDetectFilter "filter"
#define kParamEdgeDetectFilterLabel "Filter"
#define kParamEdgeDetectFilterHintV4 "Edge detection filter. If the blur size is not zero, it is used as the kernel size for quasi-Gaussian, Gaussian, box, triangle and quadratic filters. For the simple, rotation-invariant, Sobel and Prewitt filters, the image is pre-blurred with a Gaussian filter."
#define kParamEdgeDetectFilterHint kParamEdgeDetectFilterHintV4 " " \
    "The Sobel and Prewitt kernels are not normalized unless Normalize is checked: on a ramp of slope 1, their gradient is 8 (Sobel) or 6 (Prewitt), instead of 1 for the other filters."
#define kParamEdgeDetectFilterOptionSimple "Simple", "Gradient is estimated by centered finite differences.", "simple"
#define kParamEdgeDetectFilterOptionSobel "Sobel", "Compute gradient using the Sobel 3x3 filter.", "sobel"
#define kParamEdgeDetectFilterOptionRotationInvariant "Rotation Invariant", "Compute gradient using a 3x3 rotation-invariant filter.", "rotinvariant"
#define kParamEdgeDetectFilterOptionQuasiGaussian "Quasi-Gaussian", "Quasi-Gaussian filter (0-order recursive Deriche filter, faster) - IIR (infinite support / impulsional response).", "quasigaussian"
#define kParamEdgeDetectFilterOptionGaussian "Gaussian", "Gaussian filter (Van Vliet recursive Gaussian filter, more isotropic, slower) - IIR (infinite support / impulsional response).", "gaussian"
#define kParamEdgeDetectFilterOptionBox "Box", "Box filter - FIR (finite support / impulsional response).", "box"
#define kParamEdgeDetectFilterOptionTriangle "Triangle", "Triangle/tent filter - FIR (finite support / impulsional response).", "triangle"
#define kParamEdgeDetectFilterOptionQuadratic "Quadratic", "Quadratic filter - FIR (finite support / impulsional response).", "quadratic"
#define kParamEdgeDetectFilterOptionPrewitt "Prewitt", "Compute gradient using the Prewitt 3x3 filter.", "prewitt"
#define kParamEdgeDetectFilterDefault eEdgeDetectFilterSobel
#define kParamEdgeDetectFilterDefaultV4 eEdgeDetectFilterGaussian
enum EdgeDetectFilterEnum
{
    eEdgeDetectFilterSimple = 0,
    eEdgeDetectFilterSobel,
    eEdgeDetectFilterRotationInvariant,
    eEdgeDetectFilterQuasiGaussian,
    eEdgeDetectFilterGaussian,
    eEdgeDetectFilterBox,
    eEdgeDetectFilterTriangle,
    eEdgeDetectFilterQuadratic,
    eEdgeDetectFilterPrewitt, // last: added in 5.0 (issue #314)
};

#define kParamEdgeDetectNormalize "normalize"
#define kParamEdgeDetectNormalizeLabel "Normalize"
#define kParamEdgeDetectNormalizeHint "Divide the Sobel and Prewitt kernels by the sum of the absolute values of their weights (8 and 6), so that a ramp of slope 1 gives 1, as with the other filters. Off by default. Only for the Sobel and Prewitt filters."

#define kParamEdgeDetectMultiChannel "multiChannel"
#define kParamEdgeDetectMultiChannelLabel "Multi-Channel"
#define kParamEdgeDetectMultiChannelHintV4 "Operation used to combine multi-channel (e.g. color) gradients into an edge detector. This parameter has no effect if a single channel (e.g. alpha) is processed."
#define kParamEdgeDetectMultiChannelHint "Operation used to combine multi-channel (e.g. color) gradients into an edge detector. If a single channel (e.g. alpha) is processed, Sum gives the sum of the absolute values of its horizontal and vertical gradients, and the other operations its gradient magnitude."
#define kParamEdgeDetectMultiChannelOptionSeparateV4 "Separate", "The gradient magnitude is computed in each channel separately, and the output is a color edge image.", "separate"
#define kParamEdgeDetectMultiChannelOptionSeparate "Separate", "The gradient magnitude is computed in each channel separately, and the output is a color edge image. With the Alpha output, the matte is the sum of the per-channel gradient magnitudes.", "separate"
#define kParamEdgeDetectMultiChannelOptionRMS "RMS", "The RMS of per-channel gradients magnitudes is computed.", "rms"
#define kParamEdgeDetectMultiChannelOptionMax "Max", "The maximum per-channel gradient magnitude is computed.", "max"
#define kParamEdgeDetectMultiChannelOptionTensor "Tensor", "The tensor gradient norm is computed. See Silvano Di Zenzo, A note on the gradient of a multi-image, CVGIP 33, 116-125 (1986).", "tensor"
#define kParamEdgeDetectMultiChannelOptionSum "Sum", "The sum, over the channels, of the absolute values of the horizontal and vertical gradients is computed.", "sum"
enum EdgeDetectMultiChannelEnum
{
    eEdgeDetectMultiChannelSeparate = 0,
    eEdgeDetectMultiChannelRMS,
    eEdgeDetectMultiChannelMax,
    eEdgeDetectMultiChannelTensor,
    eEdgeDetectMultiChannelSum, // last: added in 5.0 (issue #314)
};
#define kParamEdgeDetectMultiChannelDefault eEdgeDetectMultiChannelSum
#define kParamEdgeDetectMultiChannelDefaultV4 eEdgeDetectMultiChannelTensor

#define kParamEdgeDetectNMS "nms"
#define kParamEdgeDetectNMSLabel "Non-Maxima Suppression"
#define kParamEdgeDetectNMSHint "Perform non-maxima suppression (after edge detection and erosion): only values that are maximal in the direction orthogonal to the contour are kept. For multi-channel images, the contour direction estimation depends on the multi-channel operation."

#define kParamEdgeDetectThreshold "threshold"
#define kParamEdgeDetectThresholdLabel "Threshold"
#define kParamEdgeDetectThresholdHintV4 "Edge magnitudes below this value are set to 0 (after the erosion and the non-maxima suppression). With 0, no edge is removed. " \
    kParamEdgeDetectThresholdHintScale
#define kParamEdgeDetectThresholdHint "Edge values below this value are set to 0 (after the erosion and the non-maxima suppression). With 0, no edge is removed. " \
    kParamEdgeDetectThresholdHintScale
#define kParamEdgeDetectThresholdHintScale \
    "The threshold applies to the gradient computed at the render scale, which is not rescaled: at a proxy scale, the gradients are different, so different edges may be kept."

#define kParamEdgeDetectOutput "output"
#define kParamEdgeDetectOutputLabel "Output"
#define kParamEdgeDetectOutputHint "Where the edges are written."
#define kParamEdgeDetectOutputOptionProcessed "Processed Channels", "The edges replace the processed channels (see Multi-Channel).", "processed"
#define kParamEdgeDetectOutputOptionAlpha "Alpha", "One edge matte, computed from the processed channels (see Multi-Channel), is written into alpha, and R, G and B are kept. An RGB input gets an alpha channel, if the host allows it.", "alpha"
enum EdgeDetectOutputEnum
{
    eEdgeDetectOutputProcessed = 0,
    eEdgeDetectOutputAlpha,
};
#define kParamEdgeDetectOutputDefault eEdgeDetectOutputAlpha // version 5 only

#define kParamEdgeDetectErode "erodeSize"
#define kParamEdgeDetectErodeLabel "Erode Size"
#define kParamEdgeDetectErodeHint "Size of the erosion performed after edge detection. A negative value performs a dilation."

#define kParamEdgeDetectBlur "blurSize"
#define kParamEdgeDetectBlurLabel "Blur Size"
#define kParamEdgeDetectBlurHint "Size of the blur kernel applied before edge detection."

// EdgeDetectWrapper: the pre-blur and the post-erosion, in a group as in the node of the same name
#define kGroupEdgeDetectWrapper "preBlurPostErode"
#define kGroupEdgeDetectWrapperLabel "PreBlur/PostErode"
#define kParamEdgeDetectWrapperErodeHint "Erode (positive) or dilate (negative) the edges after the edge detection and the Threshold, by this size in pixels along x and y (x: divided by the pixel aspect ratio), as ErodeBlurCImg does with Blur 0 and Quality 15. The result is clamped to [0,1]. 0 leaves the edges unchanged."
#define kParamEdgeDetectWrapperBlurHint "Size of the blur applied before the edge detection, along x and y, in pixels (x: divided by the pixel aspect ratio): the FIR Gaussian filter of BlurCImg, whose full width at half maximum is the size, the nearest pixel being repeated outside the image. A negative size is its magnitude. With the Quasi-Gaussian, Gaussian, Box, Triangle and Quadratic detectors, the size of their derivative filter instead."
#define kParamEdgeDetectWrapperBlurQuality "blurQuality"
#define kParamEdgeDetectWrapperBlurQualityLabel "Blur Quality"
#define kParamEdgeDetectWrapperBlurQualityHint "The Quality of the blur before the edge detection: above a blur size of Quality pixels, " kParamQualityHintReduction " Only for the Simple, Sobel, Rotation Invariant and Prewitt detectors."
#define kParamEdgeDetectWrapperNMSHint "Perform non-maxima suppression after the edge detection, before the Threshold: only values that are maximal in the direction orthogonal to the contour are kept. For multi-channel images, the contour direction estimation depends on the multi-channel operation."
#define kParamEdgeDetectWrapperThresholdHint "Edge values below this value are set to 0 (after the non-maxima suppression, before the erosion). With 0, no edge is removed. " \
    kParamEdgeDetectThresholdHintScale

#define kParamExpandRoD "expandRoD"
#define kParamExpandRoDLabel "Expand RoD"
#define kParamExpandRoDHint "Expand the source region of definition by 1.5*size (3.6*sigma)."

#define kParamCropToFormat "cropToFormat"
#define kParamCropToFormatLabel "Crop To Format"
#define kParamCropToFormatHint "If the source is inside the format and the effect extends it outside of the format, crop it to avoid unnecessary calculations. To avoid unwanted crops, only the borders that were inside of the format in the source clip will be cropped."

#define kParamAlphaThreshold "alphaThreshold"
#define kParamAlphaThresholdLabel "Alpha Threshold"
#define kParamAlphaThresholdHint "If this value is non-zero, any alpha value below this is set to zero. This is only useful for IIR filters (Gaussian and Quasi-Gaussian), which may produce alpha values very close to zero due to arithmetic precision. Remind that, in theory, a black image with a single white pixel should produce non-zero values everywhere, but a few VFX tricks rely on the fact that alpha should be zero far from the alpha edges (e.g. the premult-blur-unpremult trick to fill holes)). A threshold value of 0.003 is reasonable, and values between 0.001 and 0.01 are usually enough to remove these artifacts."

typedef cimgpix_t T;
using namespace cimg_library;

#if cimg_version < 160
#define cimgblur_internal_vanvliet
#endif

#if cimg_version < 200
// cimg pre-2.0.0's box filter broke TestPIK (check the output of the PIKColor, it should be almost solid green)
// the reason is:
// - sum in _cimg_blur_box_apply should be double, not Tfloat
// other possible issues (which do not affect BlurCImg, since T=float in our case):
// - win shound be CImg<T> not CImg<Tfloat>
// - next and prev should be T not Tfloat
// this was fixed in https://github.com/dtschump/CImg/commit/2067bd0765d23afc4c41b706bc57d094a2dce51d
#define cimgblur_internal_boxfilter
#endif

// Exponentiation by squaring
// works with positive or negative integer exponents
template<typename T>
T
ipow(T base,
     int exp)
{
    T result = T(1);

    if (exp >= 0) {
        while (exp) {
            if (exp & 1) {
                result *= base;
            }
            exp >>= 1;
            base *= base;
        }
    } else {
        exp = -exp;
        while (exp) {
            if (exp & 1) {
                result /= base;
            }
            exp >>= 1;
            base *= base;
        }
    }

    return result;
}

#ifdef cimgblur_internal_boxfilter

// see cimg_library::CImg::cimg_blur_box_apply
static inline
T
get_data(const T *ptr,
         const int N,
         const std::size_t off,
         const bool boundary_conditions,
         const int x)
{
    assert(N >= 1);
    if (x < 0) {
        return boundary_conditions ? ptr[0] : T();
    }
    if (x >= N) {
        return boundary_conditions ? ptr[(N - 1) * off] : T();
    }

    return ptr[x * off];
}

// [internal] Apply a box/triangle/quadratic filter (used by CImg<T>::boxfilter() and CImg<T>::blur_box()).
/**
   \param ptr the pointer of the data
   \param N size of the data
   \param boxsize Size of the box filter (can be subpixel).
   \param off the offset between two data point
   \param iter number of iterations (1 = box, 2 = triangle, 3 = quadratic)
   \param order the order of the filter 0 (smoothing), 1st derivtive, 2nd derivative, 3rd derivative
   \param boundary_conditions Boundary conditions. Can be <tt>{ 0=dirichlet | 1=neumann }</tt>.
 **/
// see cimg_library::CImg::cimg_blur_box_apply
static void
_cimg_blur_box_apply(T *ptr,
                     const float boxsize,
                     const int N,
                     const std::size_t off,
                     const int order,
                     const bool boundary_conditions,
                     const unsigned int nb_iter)
{
    // smooth
    if ( (boxsize > 1.) && (nb_iter > 0) ) {
        int w2 = (int)(boxsize - 1) / 2;
        int winsize = 2 * w2 + 1;
        double frac = (boxsize - winsize) / 2.;
        std::vector<T> win(winsize);
        for (unsigned int iter = 0; iter<nb_iter; ++iter) {
            // prepare for first iteration
            double sum = 0; // window sum
            for (int x = -w2; x <= w2; ++x) {
                win[x + w2] = get_data(ptr, N, off, boundary_conditions, x);
                sum += win[x + w2];
            }
            int ifirst = 0;
            int ilast = 2 * w2;
            T prev = get_data(ptr, N, off, boundary_conditions, -w2 - 1);
            T next = get_data(ptr, N, off, boundary_conditions, +w2 + 1);
            // main loop
            for (int x = 0; x < N - 1; ++x) {
                // add partial pixels
                const double sum2 = sum + frac * (prev + next);
                // fill result
                ptr[x * off] = sum2 / boxsize;
                // advance for next iteration
                prev = win[ifirst];
                sum -= prev;
                ifirst = (ifirst + 1) % winsize;
                ilast = (ilast + 1) % winsize;
                assert( (ilast + 1) % winsize == ifirst ); // it is a circular buffer
                win[ilast] = next;
                sum += next;
                next = get_data(ptr, N, off, boundary_conditions, x + w2 + 2);
            }
            // last iteration
            // add partial pixels
            const double sum2 = sum + frac * (prev + next);
            // fill result
            ptr[(N - 1) * off] = (T)(sum2 / boxsize);
        }
    }
    // derive
    switch (order) {
    case 0:
        // nothing to do
        break;
    case 1: {
        T p = get_data(ptr, N, off, boundary_conditions, -1);
        T c = get_data(ptr, N, off, boundary_conditions, 0);
        T n = get_data(ptr, N, off, boundary_conditions, +1);
        for (int x = 0; x < N - 1; ++x) {
            ptr[x * off] = (n - p) / 2.;
            // advance
            p = c;
            c = n;
            n = get_data(ptr, N, off, boundary_conditions, x + 2);
        }
        // last pixel
        ptr[(N - 1) * off] = (n - p) / 2.;
    }
    break;
    case 2: {
        T p = get_data(ptr, N, off, boundary_conditions, -1);
        T c = get_data(ptr, N, off, boundary_conditions, 0);
        T n = get_data(ptr, N, off, boundary_conditions, +1);
        for (int x = 0; x < N - 1; ++x) {
            ptr[x * off] = n - 2 * c + p;
            // advance
            p = c;
            c = n;
            n = get_data(ptr, N, off, boundary_conditions, x + 2);
        }
        // last pixel
        ptr[(N - 1) * off] = n - 2 * c + p;
    }
    break;
    }
} // _cimg_box_apply

//! Box/Triangle/Quadratic filter.
/**
   \param width width of the box filter
   \param iter number of iterations (1 = box, 2 = triangle, 3 = quadratic)
   \param order the order of the filter 0,1,2,3
   \param axis  Axis along which the filter is computed. Can be <tt>{ 'x' | 'y' | 'z' | 'c' }</tt>.
   \param boundary_conditions Boundary conditions. Can be <tt>{ 0=dirichlet | 1=neumann }</tt>.
 **/
/*
 The box filter of width s has the impulse response:
 x < -s/2 or x > s/2: y = 0
 x >= -s/2 and x <= s/2: y = 1/s

 The triangle filter of width s has the impulse response:
 x < -s or x > s: y = 0
 x >= -s and x <= 0: y = 1/s + x/(s*s) = int(1/s^2, t = -(1/2)*s .. x+(1/2)*s)
 x > 0 and x <= s: y = 1/s - x/(s*s)

 The quadratic filter of width s has the impulse response:
 x < -s*3/2 or x > s*3/2: y = 0
 x >= -s*3/2 and x <= -s/2: y = (4*x^2 + 12*x*s + 9s^2) / (8s^3) = simplify(int((1/s)*(1/s+t/(s*s)), t = -s .. x+(1/2)*s));

 x >= -s/2 and x <= s/2: y = (-4x^2 + 3s^2) / (4s^3) = simplify(int((1/s)*(1/s+t/(s*s)), t = x-(1/2)*s .. 0)+int((1/s)*(1/s-t/(s*s)), t = 0 .. x+(1/2)*s));

 x >= s/2 and x <= s*3/2: y = (4x^2 - 12xs + 9s^2) / (8s^3)

 The equation of a step edge is:
 x<=0: y=0
 x>0: y=1

 The convolution of the step edge with the box filter of width s is:
 x < -s/2: y = 0
 x >= -s/2 and x <= s/2: y = 1/2 + x/s
 x > s/2: y = 1
 
 The convolution of the step edge with the triangle filter of width s is:
 x < -s: y = 0
 x >= -s and x <= 0: y = 1/2 + x/s + x^2/(2*s^2)
 x > 0 and x <= s: y = 1/2 + x/s - x^2/(2*s^2)
 x > s: y = 1
 */
// see cimg_library::CImg::boxfilter(), this function has the additional parameter "order" to compute derivatives
static void
boxfilter(CImg<T>& img,
          const float boxsize,
          const int order,
          const char axis = 'x',
          const bool boundary_conditions = true,
          const unsigned int nb_iter = 1)
{
    if ( img.is_empty() || !boxsize || ( (boxsize <= 1.f) && !order ) ) {
        return /* *this*/;
    }
    const unsigned int _width = img._width, _height = img._height, _depth = img._depth, _spectrum = img._spectrum;
    const char naxis = cimg::lowercase(axis); // was cimg::uncase(axis) before CImg 1.7.2
    const float nboxsize = (boxsize >= 0) ? boxsize : -boxsize * (naxis=='x'?_width:
                                                                  naxis=='y'?_height:
                                                                  naxis=='z'?_depth:
                                                                  _spectrum) / 100;
    switch (naxis) {
    case 'x': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forYZC(img, y, z, c)
        _cimg_blur_box_apply(img.data(0, y, z, c), nboxsize, img._width, 1U, order, boundary_conditions, nb_iter);
        break;
    }
    case 'y': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXZC(img, x, z, c)
        _cimg_blur_box_apply(img.data(x, 0, z, c), nboxsize, _height, static_cast<std::size_t>(_width), order, boundary_conditions, nb_iter);
        break;
    }
    case 'z': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXYC(img, x, y, c)
        _cimg_blur_box_apply(img.data(x, y, 0, c), nboxsize, _depth, static_cast<std::size_t>(_width) * _height,
                             order, boundary_conditions, nb_iter);
        break;
    }
    default: {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXYZ(img, x, y, z)
        _cimg_blur_box_apply(img.data(x, y, z, 0), nboxsize, _spectrum, static_cast<std::size_t>(_width) * _height * _depth,
                             order, boundary_conditions, nb_iter);
    }
    }
    /* *this*/
}
#endif // cimgblur_internal_boxfilter

#ifdef cimgblur_internal_vanvliet
// [internal] Apply a recursive filter (used by CImg<T>::vanvliet()).
/**
   \param ptr the pointer of the data
   \param filter the coefficient of the filter in the following order [n,n-1,n-2,n-3].
   \param N size of the data
   \param off the offset between two data point
   \param order the order of the filter 0 (smoothing), 1st derivtive, 2nd derivative, 3rd derivative
   \param boundary_conditions Boundary conditions. Can be <tt>{ 0=dirichlet | 1=neumann }</tt>.
   \note dirichlet boundary conditions have a strange behavior. And
   boundary condition should be corrected using Bill Triggs method (IEEE trans on Sig Proc 2005).
 **/
template <int K>
static void
_cimg_recursive_apply(T *data,
                      const double filter[],
                      const int N,
                      const std::size_t off,
                      const int order,
                      const bool boundary_conditions)
{
    double val[K];  // res[n,n-1,n-2,n-3,..] or res[n,n+1,n+2,n+3,..]
    const double
        sumsq = filter[0],
        sum = sumsq * sumsq,
        b1 = filter[1], b2 = filter[2], b3 = filter[3],
        a3 = b3,
        a2 = b2,
        a1 = b1,
        scaleM = 1.0 / ( (1.0 + a1 - a2 + a3) * (1.0 - a1 - a2 - a3) * (1.0 + a2 + (a1 - a3) * a3) );
    double M[9]; // Triggs matrix (for K == 4)

    if (K == 4) {
        M[0] = scaleM * (-a3 * a1 + 1.0 - a3 * a3 - a2);
        M[1] = scaleM * (a3 + a1) * (a2 + a3 * a1);
        M[2] = scaleM * a3 * (a1 + a3 * a2);
        M[3] = scaleM * (a1 + a3 * a2);
        M[4] = -scaleM * (a2 - 1.0) * (a2 + a3 * a1);
        M[5] = -scaleM * a3 * (a3 * a1 + a3 * a3 + a2 - 1.0);
        M[6] = scaleM * (a3 * a1 + a2 + a1 * a1 - a2 * a2);
        M[7] = scaleM * (a1 * a2 + a3 * a2 * a2 - a1 * a3 * a3 - a3 * a3 * a3 - a3 * a2 + a3);
        M[8] = scaleM * a3 * (a1 + a3 * a2);
    }
    switch (order) {
    case 0: {
        const double iplus = (boundary_conditions ? data[(N - 1) * off] : 0);
        for (int pass = 0; pass < 2; ++pass) {
            if ( !pass || ( K != 4) ) {
                for (int k = 1; k < K; ++k) {
                    val[k] = (boundary_conditions ? *data / sumsq : 0);
                }
            } else {
                /* apply Triggs border condition */
                const double
                    uplus = iplus / (1.0 - a1 - a2 - a3),
                    vplus = uplus / (1.0 - b1 - b2 - b3),
                    p1 = val[1],
                    p2 = val[2],
                    p3 = val[3],
                    unp = p1 - uplus,
                    unp1 = p2 - uplus,
                    unp2 = p3 - uplus;
                val[0] = (M[0] * unp + M[1] * unp1 + M[2] * unp2 + vplus) * sum;
                val[1] = (M[3] * unp + M[4] * unp1 + M[5] * unp2 + vplus) * sum;
                val[2] = (M[6] * unp + M[7] * unp1 + M[8] * unp2 + vplus) * sum;
                *data = (T)val[0];
                data -= off;
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            for (int n = (pass && K == 4); n < N; ++n) {
                val[0] = (*data);
                if (pass) {
                    val[0] *= sum;
                }
                for (int k = 1; k < K; ++k) {
                    val[0] += val[k] * filter[k];
                }
                *data = (T)val[0];
                if (!pass) {
                    data += off;
                } else {
                    data -= off;
                }
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            if (!pass) {
                data -= off;
            }
        }
    }
    break;
    case 1: {
        double x[3];     // [front,center,back]
        for (int pass = 0; pass < 2; ++pass) {
            if ( !pass || ( K != 4) ) {
                for (int k = 0; k < 3; ++k) {
                    x[k] = (boundary_conditions ? *data : 0);
                }
                for (int k = 0; k < K; ++k) {
                    val[k] = 0;
                }
            } else {
                /* apply Triggs border condition */
                const double
                    unp = val[1],
                    unp1 = val[2],
                    unp2 = val[3];
                val[0] = (M[0] * unp + M[1] * unp1 + M[2] * unp2) * sum;
                val[1] = (M[3] * unp + M[4] * unp1 + M[5] * unp2) * sum;
                val[2] = (M[6] * unp + M[7] * unp1 + M[8] * unp2) * sum;
                *data = (T)val[0];
                data -= off;
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            for (int n = (pass && K == 4); n < N - 1; ++n) {
                if (!pass) {
                    x[0] = *(data + off);
                    val[0] = 0.5f * (x[0] - x[2]);
                } else {
                    val[0] = (*data) * sum;
                }
                for (int k = 1; k < K; ++k) {
                    val[0] += val[k] * filter[k];
                }
                *data = (T)val[0];
                if (!pass) {
                    data += off;
                    for (int k = 2; k > 0; --k) {
                        x[k] = x[k - 1];
                    }
                } else {
                    data -= off;
                }
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            *data = (T)0;
        }
    }
    break;
    case 2: {
        double x[3];     // [front,center,back]
        for (int pass = 0; pass < 2; ++pass) {
            if ( !pass || ( K != 4) ) {
                for (int k = 0; k < 3; ++k) {
                    x[k] = (boundary_conditions ? *data : 0);
                }
                for (int k = 0; k < K; ++k) {
                    val[k] = 0;
                }
            } else {
                /* apply Triggs border condition */
                const double
                    unp = val[1],
                    unp1 = val[2],
                    unp2 = val[3];
                val[0] = (M[0] * unp + M[1] * unp1 + M[2] * unp2) * sum;
                val[1] = (M[3] * unp + M[4] * unp1 + M[5] * unp2) * sum;
                val[2] = (M[6] * unp + M[7] * unp1 + M[8] * unp2) * sum;
                *data = (T)val[0];
                data -= off;
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            for (int n = (pass && K == 4); n < N - 1; ++n) {
                if (!pass) {
                    x[0] = *(data + off); val[0] = (x[1] - x[2]);
                } else                                                            {
                    x[0] = *(data - off); val[0] = (x[2] - x[1]) * sum;
                }
                for (int k = 1; k < K; ++k) {
                    val[0] += val[k] * filter[k];
                }
                *data = (T)val[0];
                if (!pass) {
                    data += off;
                } else {
                    data -= off;
                }
                for (int k = 2; k > 0; --k) {
                    x[k] = x[k - 1];
                }
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            *data = (T)0;
        }
    }
    break;
    case 3: {
        double x[3];     // [front,center,back]
        for (int pass = 0; pass < 2; ++pass) {
            if ( !pass || ( K != 4) ) {
                for (int k = 0; k < 3; ++k) {
                    x[k] = (boundary_conditions ? *data : 0);
                }
                for (int k = 0; k < K; ++k) {
                    val[k] = 0;
                }
            } else {
                /* apply Triggs border condition */
                const double
                    unp = val[1],
                    unp1 = val[2],
                    unp2 = val[3];
                val[0] = (M[0] * unp + M[1] * unp1 + M[2] * unp2) * sum;
                val[1] = (M[3] * unp + M[4] * unp1 + M[5] * unp2) * sum;
                val[2] = (M[6] * unp + M[7] * unp1 + M[8] * unp2) * sum;
                *data = (T)val[0];
                data -= off;
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            for (int n = (pass && K == 4); n < N - 1; ++n) {
                if (!pass) {
                    x[0] = *(data + off); val[0] = (x[0] - 2 * x[1] + x[2]);
                } else                                                                     {
                    x[0] = *(data - off); val[0] = 0.5f * (x[2] - x[0]) * sum;
                }
                for (int k = 1; k < K; ++k) {
                    val[0] += val[k] * filter[k];
                }
                *data = (T)val[0];
                if (!pass) {
                    data += off;
                } else {
                    data -= off;
                }
                for (int k = 2; k > 0; --k) {
                    x[k] = x[k - 1];
                }
                for (int k = K - 1; k > 0; --k) {
                    val[k] = val[k - 1];
                }
            }
            *data = (T)0;
        }
    }
    break;
    } // switch
} // _cimg_recursive_apply

//! Van Vliet recursive Gaussian filter.
/**
   \param sigma standard deviation of the Gaussian filter
   \param order the order of the filter 0,1,2,3
   \param axis  Axis along which the filter is computed. Can be <tt>{ 'x' | 'y' | 'z' | 'c' }</tt>.
   \param boundary_conditions Boundary conditions. Can be <tt>{ 0=dirichlet | 1=neumann }</tt>.
   \note dirichlet boundary condition has a strange behavior

   I.T. Young, L.J. van Vliet, M. van Ginkel, Recursive Gabor filtering.
   IEEE Trans. Sig. Proc., vol. 50, pp. 2799-2805, 2002.

   (this is an improvement over Young-Van Vliet, Sig. Proc. 44, 1995)

   Boundary conditions (only for order 0) using Triggs matrix, from
   B. Triggs and M. Sdika. Boundary conditions for Young-van Vliet
   recursive filtering. IEEE Trans. Signal Processing,
   vol. 54, pp. 2365-2367, 2006.
 **/
void
vanvliet(CImg<T>& img,
         const float sigma,
         const int order,
         const char axis = 'x',
         const bool boundary_conditions = true)
{
    if ( img.is_empty() ) {
        return /* *this*/;
    }
    const unsigned int _width = img._width, _height = img._height, _depth = img._depth, _spectrum = img._spectrum;
    const char naxis = cimg::uncase(axis);
    const float nsigma = sigma >= 0 ? sigma : -sigma * (naxis == 'x' ? _width : naxis == 'y' ? _height : naxis == 'z' ? _depth : _spectrum) / 100;
    if ( img.is_empty() || ( (nsigma < 0.1f) && !order ) ) {
        return /* *this*/;
    }
    const double
        nnsigma = nsigma < 0.1f ? 0.1f : nsigma,
        m0 = 1.16680, m1 = 1.10783, m2 = 1.40586,
        m1sq = m1 * m1, m2sq = m2 * m2,
        q = ( nnsigma < 3.556 ? -0.2568 + 0.5784 * nnsigma + 0.0561 * nnsigma * nnsigma : 2.5091 + 0.9804 * (nnsigma - 3.556) ),
        qsq = q * q,
        scale = (m0 + q) * (m1sq + m2sq + 2 * m1 * q + qsq),
        b1 = -q * (2 * m0 * m1 + m1sq + m2sq + (2 * m0 + 4 * m1) * q + 3 * qsq) / scale,
        b2 = qsq * (m0 + 2 * m1 + 3 * q) / scale,
        b3 = -qsq * q / scale,
        B = ( m0 * (m1sq + m2sq) ) / scale;
    double filter[4];
    filter[0] = B; filter[1] = -b1; filter[2] = -b2; filter[3] = -b3;
    switch (naxis) {
    case 'x': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forYZC(img, y, z, c)
        _cimg_recursive_apply<4>(img.data(0, y, z, c), filter, img._width, 1U, order, boundary_conditions);
    }
    break;
    case 'y': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXZC(img, x, z, c)
        _cimg_recursive_apply<4>(img.data(x, 0, z, c), filter, _height, static_cast<std::size_t>(_width), order, boundary_conditions);
    }
    break;
    case 'z': {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXYC(img, x, y, c)
        _cimg_recursive_apply<4>(img.data(x, y, 0, c), filter, _depth, static_cast<std::size_t>(_width) * _height,
                                 order, boundary_conditions);
    }
    break;
    default: {
        cimg_pragma_openmp(parallel for collapse(3) if (_width>=256 && _height*_depth*_spectrum>=16))
        cimg_forXYZ(img, x, y, z)
        _cimg_recursive_apply<4>(img.data(x, y, z, 0), filter, _spectrum, static_cast<std::size_t>(_width) * _height * _depth,
                                 order, boundary_conditions);
    }
    }
    /* *this*/
} // vanvliet

#endif // cimg_version < 160

/// Blur plugin
struct CImgBlurParams
{
    double sizex, sizey; // sizex takes PixelAspectRatio into account
    double par; // the source pixel aspect ratio, 1 if not connected (Coords::parOrOne)
    double erodeSize;
    double erodeSizeX, erodeSizeY; // ErodeBlur version 5: the signed sizes (x not divided by the PAR)
    int erodeQuality; // ErodeBlur version 5
    int quality; // Blur version 5: the Quality of the FIR Gaussian, Box, Triangle and Quadratic filters
                 // (0: no reduction; -1: no Quality, the other plug-ins and versions)
    double erodeBlur;
    double sharpenSoftenAmount;
    double sharpenSoftenMinimum; // version 5
    double sharpenSoftenMaximum; // version 5
    int orderX;
    int orderY;
    double bloomRatio;
    int count;
    bool edgeExtendPremult;
    double edgeExtendSize;
    bool edgeExtendUnpremult;
    ColorspaceEnum colorspace;
    int boundary_i;
    FilterEnum filter;
    EdgeDetectFilterEnum edgeDetectFilter;
    EdgeDetectMultiChannelEnum edgeDetectMultiChannel;
    bool edgeDetectOutputAlpha; // one edge matte, written into alpha
    bool edgeDetectAlphaIsInput; // Process A: the alpha channel is also an input (edgeDetectOutputAlpha)
    bool edgeDetectNormalize; // divide the Sobel and Prewitt kernels by 8 and 6 (always in version 4)
    bool edgeDetectNMS;
    double edgeDetectThreshold;
    double preBlurX, preBlurY; // EdgeDetectWrapper: the sizes of the blur before the edge detection (x divided by the PAR), else 0
    int preBlurQuality; // EdgeDetectWrapper: the Blur Quality of that blur
    bool expandRoD;
    bool cropToFormat;
    double alphaThreshold;
    const char *unknownChoice; // the error message of a Choice value that is not an option (#499), else NULL
};

enum BlurPluginEnum
{
    eBlurPluginBlur,
    eBlurPluginLaplacian,
    eBlurPluginSharpen,
    eBlurPluginSoften,
    eBlurPluginChromaBlur,
    eBlurPluginBloom,
    eBlurPluginErodeBlur,
    eBlurPluginEdgeExtend,
    eBlurPluginEdgeDetect,
    eBlurPluginEdgeDetectWrapper, // EdgeDetect version 5 between a pre-blur and a post-erosion (CImgBlurPlugin: _edgeDetectWrapper)
};

// Blur, Laplacian, Sharpen and Soften: the plug-ins that have the FIR Gaussian filter from version 5
inline bool
isFIRFamily(BlurPluginEnum blurPlugin)
{
    switch (blurPlugin) {
    case eBlurPluginBlur:
    case eBlurPluginLaplacian:
    case eBlurPluginSharpen:
    case eBlurPluginSoften:
        return true;
    case eBlurPluginChromaBlur:
    case eBlurPluginBloom:
    case eBlurPluginErodeBlur:
    case eBlurPluginEdgeExtend:
    case eBlurPluginEdgeDetect:
    case eBlurPluginEdgeDetectWrapper:
        break;
    }

    return false;
}

// the latest major version of each plug-in
inline int
latestMajorVersion(BlurPluginEnum blurPlugin)
{
    if ( isFIRFamily(blurPlugin) ) {
        return kPluginVersionMajorFIR;
    }

    if (blurPlugin == eBlurPluginErodeBlur) {
        return kPluginVersionMajorErodeBlur;
    }

    if (blurPlugin == eBlurPluginEdgeDetectWrapper) {
        return kPluginVersionMajorEdgeDetectWrapper;
    }

    if (blurPlugin == eBlurPluginChromaBlur) {
        return kPluginVersionMajorChromaBlur;
    }

    if (blurPlugin == eBlurPluginBloom) {
        return kPluginVersionMajorBloom;
    }

    if (blurPlugin == eBlurPluginEdgeExtend) {
        return kPluginVersionMajorEdgeExtend;
    }

    return (blurPlugin == eBlurPluginEdgeDetect) ? kPluginVersionMajorEdgeDetect : kPluginVersionMajor;
}

// the mask clamp of version majorVersion of blurPlugin (after innerBlurPlugin and innerMajorVersion)
inline MaskClampEnum
maskClampOf(BlurPluginEnum blurPlugin,
            int majorVersion)
{
    if ( isFIRFamily(blurPlugin) ) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampFIR);
    }
    if (blurPlugin == eBlurPluginErodeBlur) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampErodeBlur);
    }
    if (blurPlugin == eBlurPluginEdgeDetect) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampEdgeDetect);
    }
    if (blurPlugin == eBlurPluginChromaBlur) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampChromaBlur);
    }
    if (blurPlugin == eBlurPluginBloom) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampBloom);
    }
    if (blurPlugin == eBlurPluginEdgeExtend) {
        return ofxsMaskClampFromMajor(majorVersion, kVersionMaskClampEdgeExtend);
    }

    return MaskClampEnum::eMaskClampNone;
}

// EdgeDetectWrapper is EdgeDetect version 5 with a pre-blur and a post-erosion: the plug-in and the major version
// whose code it runs
inline BlurPluginEnum
innerBlurPlugin(BlurPluginEnum blurPlugin)
{
    return (blurPlugin == eBlurPluginEdgeDetectWrapper) ? eBlurPluginEdgeDetect : blurPlugin;
}

inline int
innerMajorVersion(BlurPluginEnum blurPlugin,
                  int majorVersion)
{
    return (blurPlugin == eBlurPluginEdgeDetectWrapper) ? kPluginVersionMajorEdgeDetectWrapperInner : majorVersion;
}

// true if the plug-in version has the FIR Gaussian filter (the default)
inline bool
hasFIRGaussian(BlurPluginEnum blurPlugin,
               int majorVersion)
{
    return isFIRFamily(blurPlugin) && majorVersion >= kPluginVersionMajorFIR;
}

// true if the plug-in version has the Minimum and Maximum parameters: Sharpen and Soften from version 5
inline bool
hasSharpenMinMax(BlurPluginEnum blurPlugin,
                 int majorVersion)
{
    return (blurPlugin == eBlurPluginSharpen || blurPlugin == eBlurPluginSoften) && hasFIRGaussian(blurPlugin, majorVersion);
}

// true if the plug-in version renders on the GPU (CImgBlurPlugin::renderGPU()): the latest majors of Blur,
// Laplacian, Sharpen, Soften (the FIR family) and ErodeBlur; their older versions render on the CPU only
inline bool
hasGPURender(BlurPluginEnum blurPlugin,
             int majorVersion)
{
    return hasFIRGaussian(blurPlugin, majorVersion) ||
           (blurPlugin == eBlurPluginErodeBlur && majorVersion >= kPluginVersionMajorErodeBlur);
}

// ErodeBlur version 5 (#433, #491): the erosion radii along x and y (in pixels, at the render scale), the
// sizes of the FIR Gaussian blur (makeFirKernel) along x and y, and erosion or dilation
struct ErodeBlurGeometry
{
    double rx = 0.; // the erosion radii (0: the axis is not blurred)
    double ry = 0.;
    double sx = 0.; // the blur sizes: r + max(r, 1), or 0
    double sy = 0.;
    bool erode = false; // else a dilation

    // the radius that the thresholds of a single pass use: the geometric mean of the radii of the blurred axes
    double radius() const
    {
        return (rx > 0. && ry > 0.) ? std::sqrt(rx * ry) : (std::max)(rx, ry);
    }
};

// ErodeBlur version 5: the size of the FIR Gaussian (its full width at half maximum, in pixels) that erodes or
// dilates by the radius r > 0: r + max(r, 1), twice the radius from 1 pixel on, and r + 1 below, so that even
// a tiny radius blurs the edge pixels
inline double
erodeBlurSize(double r)
{
    return r + (std::max)(r, 1.);
}

// sizeX and sizeY are the signed sizes in pixels (positive: erode). When their signs differ, only the larger
// one (x if they are equal) is applied, and the other one is taken as 0: one pass cannot erode along one axis
// and dilate along the other. An axis of size 0 (or NaN) is not blurred. Both 0: no change.
inline ErodeBlurGeometry
erodeBlurGeometry(double sizeX,
                  double sizeY)
{
    ErodeBlurGeometry g;
    double rx = std::abs(sizeX);
    double ry = std::abs(sizeY);
    if ( !(rx > 0.) ) { // also NaN
        rx = 0.;
    }
    if ( !(ry > 0.) ) {
        ry = 0.;
    }
    if ( (sizeX > 0. && sizeY < 0.) || (sizeX < 0. && sizeY > 0.) ) {
        if (rx >= ry) {
            ry = 0.;
            g.erode = (sizeX > 0.);
        } else {
            rx = 0.;
            g.erode = (sizeY > 0.);
        }
    } else {
        g.erode = (sizeX > 0. || sizeY > 0.);
    }
    if (rx > 0.) {
        g.rx = rx;
        g.sx = erodeBlurSize(rx);
    }
    if (ry > 0.) {
        g.ry = ry;
        g.sy = erodeBlurSize(ry);
    }

    return g;
}

// ErodeBlur version 5 (#490), Blur version 5: the integer factor by which a line is reduced before the blur of
// the given size (pixels: the FIR Gaussian's size, or the width of Blur's Box, Triangle or Quadratic filter),
// for the given Quality. It is the smallest one that makes the blur no larger than Quality pixels on the
// reduced image: ceil(size / Quality), at least 1. A Quality of 0 (the strongest reduction) or less reduces
// as 1 does.
inline int
reducedBlurFactor(double size,
                  int quality)
{
    quality = (std::max)(quality, 1);
    if ( !(size > quality) ) { // also for NaN
        return 1;
    }
    const double f = std::ceil(size / quality);

    return static_cast<int>( (std::min)( f, static_cast<double>(kFirGaussianMaxRadius) ) );
}

// Blur version 5: true if the Box, Triangle or Quadratic filter of the given size (pixels), sampled at the
// pixels, is the identity (also for NaN): it reaches no pixel next to the centre. Box (of width the size) and
// Triangle (of half-width the size) do so up to a size of 1; Quadratic, the quadratic B-spline of knot spacing
// the size, reaches 1.5 times the size, and does so up to a size of 2/3, so that its kernel grows from the
// identity as the size goes past 2/3.
inline bool
sampledFilterIsNoOp(FilterEnum filter,
                    double size)
{
    const double reach = (filter == eFilterQuadratic) ? 1.5 * size : size;

    return !(reach > 1.); // also for NaN
}

// Blur version 5: the radius of the half kernel of the Box, Triangle or Quadratic filter of the given size
// (pixels), sampled at the pixels (makeSampledKernel()): the last pixel that the continuous filter reaches, 0
// for the identity (sampledFilterIsNoOp()).
inline int
sampledKernelRadius(FilterEnum filter,
                    double size)
{
    if ( sampledFilterIsNoOp(filter, size) ) {
        return 0;
    }
    size = (std::min)(size, static_cast<double>(kFirGaussianMaxRadius) / 2);
    if (filter == eFilterBox) {
        return static_cast<int>( std::ceil( (size - 1.) / 2. ) );
    }

    return static_cast<int>( std::ceil( ( (filter == eFilterTriangle) ? 1. : 1.5 ) * size ) ) - 1;
}

// Blur version 5: the half kernel w(0..radius) of the Box filter of the given size (pixels, > 1: not the identity), sampled at
// the pixels: the part of each pixel that is within size/2 of the centre, divided by the size (so that a
// partial pixel at each end keeps the sum at 1 for any size).
inline std::vector<double>
makeSampledBoxKernel(double size,
                     int radius)
{
    std::vector<double> kernel(radius + 1);
    for (int i = 0; i <= radius; ++i) {
        const double covered = (std::min)(i + 0.5, size / 2.) - (std::max)(i - 0.5, -size / 2.);
        kernel[i] = (std::max)(0., covered) / size;
    }

    return kernel;
}

// Blur version 5: the half kernel w(0..radius) of the Triangle filter (1 - |i|/size) or of the Quadratic one
// (the quadratic B-spline of knot spacing size) of the given size (pixels, not the identity: > 1 for the
// Triangle, > 2/3 for the Quadratic), sampled at the pixels and
// normalized so that the full kernel sums to 1 (a no-op for an integer size).
inline std::vector<double>
makeSampledSplineKernel(bool triangle,
                        double size,
                        int radius)
{
    std::vector<double> kernel(radius + 1);
    double sum = 0.;
    for (int i = 0; i <= radius; ++i) {
        const double t = i / size;
        if (triangle) {
            kernel[i] = 1. - t;
        } else {
            kernel[i] = (t <= 0.5) ? 0.75 - t * t : 0.5 * (1.5 - t) * (1.5 - t);
        }
        sum += (i == 0) ? kernel[i] : 2. * kernel[i];
    }
    for (double& k : kernel) {
        k /= sum;
    }

    return kernel;
}

// Blur version 5: the half kernel of the Box, Triangle or Quadratic filter of the given size (pixels),
// sampled at the pixels (sampledKernelRadius()): {1} for the identity (sampledFilterIsNoOp()).
inline std::vector<double>
makeSampledKernel(FilterEnum filter,
                  double size)
{
    if ( sampledFilterIsNoOp(filter, size) ) {
        return std::vector<double>(1, 1.);
    }
    size = (std::min)(size, static_cast<double>(kFirGaussianMaxRadius) / 2);
    const int radius = sampledKernelRadius(filter, size);
    if (filter == eFilterBox) {
        return makeSampledBoxKernel(size, radius);
    }

    return makeSampledSplineKernel(filter == eFilterTriangle, size, radius);
}

// ErodeBlur version 5, Blur version 5: the half kernel that blurs a line reduced by f (reducedBlurAxis()) as
// the filter of the given size blurs the full line: the filter of size size/f, the FIR Gaussian
// (makeFirKernel()) or Blur's sampled Box, Triangle or Quadratic (makeSampledKernel()). {1} if it does not blur.
inline std::vector<double>
makeReducedKernel(FilterEnum filter,
                  double size,
                  int f)
{
    const double reducedSize = size / f;
    if (filter != eFilterGaussianFIR) {
        return makeSampledKernel(filter, reducedSize);
    }
    const int radius = firGaussianRadius(reducedSize);

    return (radius > 0) ? makeFirKernel(reducedSize, radius) : std::vector<double>(1, 1.);
}

// ErodeBlur version 5, Blur version 5: where a line of n samples, whose first sample is at the pixel
// coordinate origin, meets the image reduced by f. The reduced pixel k averages the pixels k*f .. k*f + f - 1
// (blocks aligned on the multiples of f of the pixel coordinates, so that the blocks do not depend on the
// render window, and two tiles of the same image give the same result). Pixel X takes the reduced value at the
// position of its centre, (X + 0.5)/f - 0.5, between the reduced pixels floor() and floor() + 1: the reduced
// pixels kOut0..kOut1 are enlarged, and their blur reads kNeed0..kNeed1 (radius more on each side).
// Only the samples iMin..iMax, those of the source region within the line, are read.
struct ReducedLine
{
    std::ptrdiff_t n;
    int f;
    int origin;
    std::ptrdiff_t iMin, iMax; // the samples that are read
    std::ptrdiff_t kOut0, kOut1; // the reduced pixels that are enlarged
    std::ptrdiff_t kNeed0, kNeed1; // the reduced pixels that their blur reads

    // the position, in reduced pixels, of the centre of the sample i
    double position(std::ptrdiff_t i) const
    {
        const double X = static_cast<double>(origin + i);

        return (X + 0.5) / f - 0.5;
    }
};

// the ReducedLine of the n samples from the pixel origin, reduced by f, blurred by a kernel of the given
// radius, reading the source region [rod0, rod1) (all the samples if it does not meet the line)
inline ReducedLine
makeReducedLine(std::ptrdiff_t n,
                int f,
                int origin,
                int rod0,
                int rod1,
                int radius)
{
    const std::ptrdiff_t i0 = (std::max)(std::ptrdiff_t(0), static_cast<std::ptrdiff_t>(rod0) - origin);
    const std::ptrdiff_t i1 = (std::min)(n, static_cast<std::ptrdiff_t>(rod1) - origin) - 1;
    ReducedLine r{n, f, origin, (i0 <= i1) ? i0 : 0, (i0 <= i1) ? i1 : n - 1, 0, 0, 0, 0};
    r.kOut0 = static_cast<std::ptrdiff_t>( std::floor( r.position(0) ) );
    r.kOut1 = static_cast<std::ptrdiff_t>( std::floor( r.position(n - 1) ) ) + 1;
    r.kNeed0 = r.kOut0 - radius;
    r.kNeed1 = r.kOut1 + radius;

    return r;
}

// The reduction: low[k - kNeed0] is the mean of the f samples of the reduced pixel k, for kNeed0 <= k <=
// kNeed1. Outside iMin..iMax, the nearest sample is repeated (neumann), or the samples are 0.
inline void
reduceLine(const ReducedLine& r,
           const std::vector<double>& line,
           bool neumann,
           std::vector<double>& low)
{
    for (std::ptrdiff_t k = r.kNeed0; k <= r.kNeed1; ++k) {
        double sum = 0.;
        for (int j = 0; j < r.f; ++j) {
            const std::ptrdiff_t i = k * r.f + j - r.origin;
            if (neumann) {
                sum += line[(std::min)( (std::max)(i, r.iMin), r.iMax )];
            } else if (i >= r.iMin && i <= r.iMax) {
                sum += line[i];
            }
        }
        low[k - r.kNeed0] = sum / r.f;
    }
}

// The blur of the reduced line: blurred[k - kOut0], for kOut0 <= k <= kOut1, is the convolution of low with
// the symmetric kernel (its half kernel).
inline void
blurReducedLine(const ReducedLine& r,
                const std::vector<double>& kernel,
                const std::vector<double>& low,
                std::vector<double>& blurred)
{
    const int radius = static_cast<int>(kernel.size() - 1);
    for (std::ptrdiff_t k = r.kOut0; k <= r.kOut1; ++k) {
        double v = kernel[0] * low[k - r.kNeed0];
        for (int t = 1; t <= radius; ++t) {
            v += kernel[t] * (low[k - t - r.kNeed0] + low[k + t - r.kNeed0]);
        }
        blurred[k - r.kOut0] = v;
    }
}

// The enlargement: sample i (written to p[i * stride]) is the linear interpolation of the blurred reduced
// line at the position of its centre. With an odd f, the centre of a block falls on its reduced pixel (frac
// is 0): that pixel is taken as it is, since 0 times an infinite neighbour would make a NaN (#690). The
// position u = (2X + 1)/(2f) - 1/2 is a multiple of 1/(2f) up to rounding: frac is exactly 0 at the block
// centres of an odd f, and at least about 1/(2f) away from 0 and 1 elsewhere, so the other end never has a
// weight of 1.
inline void
enlargeLine(const ReducedLine& r,
            const std::vector<double>& blurred,
            cimgpix_t* p,
            std::ptrdiff_t stride)
{
    for (std::ptrdiff_t i = 0; i < r.n; ++i) {
        const double u = r.position(i);
        const double k = std::floor(u);
        const double frac = u - k;
        const std::ptrdiff_t k0 = static_cast<std::ptrdiff_t>(k);
        const double b0 = blurred[k0 - r.kOut0];
        const double v = (frac == 0.) ? b0 : (1. - frac) * b0 + frac * blurred[k0 + 1 - r.kOut0];
        p[i * stride] = static_cast<cimgpix_t>(v);
    }
}

// ErodeBlur version 5, Blur version 5: the radius, in reduced pixels, of the half kernel that blurs a line
// reduced by f (makeReducedKernel(); firGaussian() at f = 1 has the same one)
inline int
reducedKernelRadius(FilterEnum filter,
                    double size,
                    int f)
{
    const double reducedSize = size / (std::max)(1, f);

    return (filter == eFilterGaussianFIR) ? firGaussianRadius(reducedSize) : sampledKernelRadius(filter, reducedSize);
}

// the floor of a / b, for b > 0
inline long long
floorDiv(long long a,
         long long b)
{
    return (a >= 0) ? a / b : -( (-a + b - 1) / b );
}

// ErodeBlur version 5, Blur version 5: [*reach1, *reach2), the pixels that the blur of reducedBlurAxis(), with
// the factor f and the half kernel of the given radius (in reduced pixels), spreads the pixels [x1, x2) to:
// the reduced pixels whose block meets [x1, x2), radius more on each side, then the pixels that the
// enlargement gives a nonzero weight on one of those (the position (X + 0.5)/f - 0.5 is within one reduced
// pixel of them). At f = 1, radius pixels on each side. It is exact with the Black boundary; with Nearest, it is
// the reach of the source pixels, and the repeated edges beyond it are not part of the output. The RoI reads
// more (reducedBlurMargin()): the blocks that straddle its edges.
inline void
reducedBlurReach(int x1,
                 int x2,
                 int f,
                 int radius,
                 int* reach1,
                 int* reach2)
{
    const long long ff = (std::max)(1, f);
    const long long kMin = floorDiv(x1, ff) - radius;
    const long long kMax = floorDiv(static_cast<long long>(x2) - 1, ff) + radius;
    // the first X with (X + 0.5)/f - 0.5 > kMin - 1, and the last one with (X + 0.5)/f - 0.5 < kMax + 1
    const long long first = ff * kMin - (ff + 2) / 2 + 1; // floor((-f - 1) / 2) is -((f + 2) / 2)
    const long long last = ff * kMax + (3 * ff - 2) / 2;
    const long long lo = static_cast<long long>(INT_MIN);
    const long long hi = static_cast<long long>(INT_MAX);
    *reach1 = static_cast<int>( (std::min)( (std::max)(first, lo), hi ) );
    *reach2 = static_cast<int>( (std::min)( (std::max)(last + 1, lo), hi ) );
}

// ErodeBlur version 5, Blur version 5: the FIR Gaussian blur (or Blur's Box, Triangle or Quadratic filter)
// of the given size along one axis, with the reduction factor f (reducedBlurFactor()). With f > 1, each line
// is reduced by averaging blocks of f pixels (reduceLine()), blurred by the filter of size size/f
// (blurReducedLine()), then enlarged by linear interpolation at the pixel centres (enlargeLine()); see
// ReducedLine for the geometry. Outside the source region [rod0, rod1), the nearest pixel is repeated before
// the reduction (neumann), or the pixels are black. origin is the pixel coordinate of the first sample of the
// lines. Returns false if aborted() returned true.
template <typename Aborted>
bool
reducedBlurAxis(cimg_library::CImg<cimgpix_t>& img,
                double size,
                int f,
                Axis axis,
                int origin,
                int rod0,
                int rod1,
                bool neumann,
                Aborted aborted,
                FilterEnum filter = eFilterGaussianFIR)
{
    f = (std::max)(1, f);
    if (filter == eFilterGaussianFIR && f <= 1) {
        return firGaussian(img, size, 0, axis, neumann, aborted);
    }
    if ( img.is_empty() ) {
        return true;
    }
    // Blur version 5: the Box, Triangle and Quadratic filters go through the code below with any factor
    const std::vector<double> kernel = makeReducedKernel(filter, size, f);
    const int radius = static_cast<int>(kernel.size() - 1);
    if (f <= 1 && radius == 0) {
        return true;
    }
    const ImageLines imageLines(img, axis);
    const std::ptrdiff_t n = imageLines.n();
    const std::ptrdiff_t stride = imageLines.stride();
    const std::ptrdiff_t nLines = imageLines.count();
    const ReducedLine r = makeReducedLine(n, f, origin, rod0, rod1, radius);
    // the lines are processed in parallel (OpenMP, if enabled), by blocks, as in firGaussian(): with a Quality,
    // Blur's Box, Triangle and Quadratic also take this path at f = 1, on full-resolution lines. Each thread has
    // its own buffers, allocated here: an exception must not leave the parallel region.
#if defined(_OPENMP) && defined(cimg_use_openmp)
    const int nThreads = (std::max)(1, omp_get_max_threads());
#else
    const int nThreads = 1;
#endif
    struct Buffers
    {
        std::vector<double> low, blurred, line;
    };
    std::vector<Buffers> buffers;
    try {
        buffers.assign( nThreads, Buffers{std::vector<double>(r.kNeed1 - r.kNeed0 + 1), std::vector<double>(r.kOut1 - r.kOut0 + 1),
                                          std::vector<double>(n)} );
    } catch (const std::bad_alloc&) {
        throw OFX::Exception::Suite(kOfxStatErrMemory);
    }
    const std::ptrdiff_t block = 256; // lines between two calls to aborted()
    for (std::ptrdiff_t l0 = 0; l0 < nLines; l0 += block) {
        if ( aborted() ) {
            return false;
        }
        const std::ptrdiff_t l1 = (std::min)(l0 + block, nLines);
        cimg_pragma_openmp(parallel num_threads(nThreads))
        {
#if defined(_OPENMP) && defined(cimg_use_openmp)
            Buffers& b = buffers[omp_get_thread_num()];
#else
            Buffers& b = buffers[0];
#endif
            cimg_pragma_openmp(for)
            for (std::ptrdiff_t l = l0; l < l1; ++l) {
                cimgpix_t* const p = imageLines.start(l);
                for (std::ptrdiff_t i = 0; i < n; ++i) {
                    b.line[i] = p[i * stride];
                }
                reduceLine(r, b.line, neumann, b.low);
                blurReducedLine(r, kernel, b.low, b.blurred);
                enlargeLine(r, b.blurred, p, stride);
            }
        }
    }

    return true;
}

// ErodeBlur version 5 (#433): the remap thresholds, t0 to 0 and t1 to 1 (t1 <= t0 with a negative Blur: a
// step at t0)
struct ErodeBlurThresholds
{
    double t0;
    double t1;
};

// The thresholds of a dilation of radius r (pixels, > 0) and Blur 0, high0, and how much one unit of Blur moves
// the high one, step. For r > 1, the low threshold is c - kLow/r (at least 0) and the high one c + kHigh/r, which
// Blur moves to 0.5 at Blur 1. For r <= 1, a partial dilation of the edge pixels, the high one is
// (1 + r - r^2)/(1 + 3r) - d r^2 and its step r^2/(1 + 3r) + d r^2, where d = 1/4 - c - kHigh makes both meet
// those of r > 1 at r = 1 (c + kHigh = 0.2435, and a step of 0.2565), so that the output is continuous in the
// size.
struct DilationThresholds
{
    double low;
    double high0;
    double step;
};

inline DilationThresholds
dilationThresholds(double r)
{
    constexpr double c = 0.119263;
    constexpr double kLow = 0.109473;
    constexpr double kHigh = 0.124277;
    constexpr double d = 0.25 - c - kHigh;
    const double low = (std::max)(0., c - kLow / r);
    const bool partial = (r <= 1.);
    const double high0 = partial ? (1. + r - r * r) / (1. + 3. * r) - d * r * r : c + kHigh / r;
    const double step = partial ? r * r / (1. + 3. * r) + d * r * r : 0.5 - high0;

    return {low, high0, step};
}

// The remap thresholds of an erosion (or a dilation) of radius r (pixels, > 0: the geometric mean of the x and
// y radii, ErodeBlurGeometry::radius()) and the Blur parameter: dilationThresholds(), with the high threshold
// moved by Blur, up to 1 at most (with a negative Blur, it is not limited, and may cross the low one). An
// erosion is the dilation of the complement: 1 minus these thresholds, in reverse order. As the size goes to
// 0, the blur (of width 1) still moves the edge pixels by about 0.056: only size 0 is an identity.
inline ErodeBlurThresholds
erodeBlurThresholds(double r,
                    double blur,
                    bool erode)
{
    const DilationThresholds t = dilationThresholds(r);
    const double high = (std::min)(t.high0 + blur * t.step, 1.);
    if (erode) {
        return {1. - high, 1. - t.low};
    }

    return {t.low, high};
}

// ErodeBlur: the remap of the blurred values from t0 to 0 and t1 to 1, clamped to [0,1]. stepIfCrossed
// (version 5): if t1 <= t0 (a negative Blur), a step at t0. Version 4 (from 4.1, #497): if t1 == t0, a value
// equal to both is kept (it was 0/0, NaN), so that with t0 = t1 = 0 (a dilation) a black background stays
// black, and with t0 = t1 = 1 (an erosion) an opaque area stays opaque; the output is unchanged when t1 != t0.
inline void
erodeBlurRemap(cimg_library::CImg<cimgpix_t>& cimg,
               double t0,
               double t1,
               bool stepIfCrossed)
{
    cimg_for(cimg, ptr, float) {
        if (*ptr < t0) {
            *ptr = 0.f;
        } else if (*ptr > t1 || (stepIfCrossed && t1 <= t0)) {
            *ptr = 1.f;
        } else if (t1 != t0) {
            *ptr = static_cast<float>((*ptr - t0) / (t1 - t0));
        } // else version 4 with *ptr == t0 == t1: unchanged
    }
}

/*
The convolution of the step edge with the triangle filter of width s is:
x < -s: y = 0
x >= -s and x <= 0: y = 1/2 + x/s + x^2/(2*s^2)
x > 0 and x <= s: y = 1/2 + x/s - x^2/(2*s^2)
x > s: y = 1
*/
static double
blurredStep(double s, double x)
{
    if (s <= 0) {
        return (x >= 0) ? 1. : 0.;
    }
    if (x <= -s) {
        return 0.;
    }
    if (x >= s) {
        return 1.;
    }
    double x_over_s = x/s;
    return 0.5 + x_over_s * (1. + (x < 0 ? 0.5 : -0.5) * x_over_s);
}

static void
mergeOver(const CImg<cimgpix_t> &cimgA, const CImg<cimgpix_t> &cimgB, CImg<cimgpix_t> &cimgOut)
{
    assert(cimgA.width() == cimgB.width() &&
           cimgA.height() == cimgB.height() &&
           cimgA.depth() == cimgB.depth() &&
           cimgA.spectrum() == cimgB.spectrum() &&
           cimgA.width() == cimgOut.width() &&
           cimgA.width() == cimgOut.width() &&
           cimgA.depth() == cimgOut.depth() &&
           cimgA.spectrum() == cimgOut.spectrum() &&
           cimgA.depth() == 1 &&
           cimgA.spectrum() == 4);

    cimg_pragma_openmp(parallel for collapse(2) if (cimgA.width()>=256 && cimgA.height()>=16))
    cimg_forXY(cimgOut, x, y) {
        cimgpix_t alphaA = cimgA(x, y, 0, 3);
        for (int c = 0; c < 4; ++c) {
            cimgOut(x, y, 0, c) = cimgA(x, y, 0, c) + cimgB(x, y, 0, c) * (1 - alphaA);
        }
    }
}


static void
premult(CImg<cimgpix_t> &cimg)
{
    assert(cimg.depth() == 1 &&
           cimg.spectrum() == 4);

    cimg_pragma_openmp(parallel for collapse(2) if (cimg.width()>=256 && cimg.height()>=16))
    cimg_forXY(cimg, x, y) {
        cimgpix_t alpha = cimg(x, y, 0, 3);
        for (int c = 0; c < 3; ++c) {
            cimg(x, y, 0, c) *= alpha;
        }
    }
}

static void
unpremult(CImg<cimgpix_t> &cimg)
{
    assert(cimg.depth() == 1 &&
           cimg.spectrum() == 4);

    cimg_pragma_openmp(parallel for collapse(2) if (cimg.width()>=256 && cimg.height()>=16))
    cimg_forXY(cimg, x, y) {
        cimgpix_t alpha = cimg(x, y, 0, 3);
        // every alpha above 0, however small (a quotient beyond the float range gives +-inf); 0, a negative alpha
        // and NaN keep the colour
        if (alpha > 0.f) {
            for (int c = 0; c < 3; ++c) {
                cimg(x, y, 0, c) /= alpha;
            }
        }
    }
}


// convert chromaticity (x,y) and Yy, the luminance Y divided by y (0 where y is 0), to the X and Z tristimulus values
static inline void
xyYToXYZ(float x,
         float y,
         float Yy,
         float *X,
         float *Z)
{
    *X = x * Yy;
    *Z = (1.f - x - y) * Yy;
}


class CImgBlurPlugin
    : public CImgFilterPluginHelper<CImgBlurParams, false>
{
public:

    CImgBlurPlugin(OfxImageEffectHandle handle,
                   BlurPluginEnum blurPlugin = eBlurPluginBlur,
                   int majorVersion = kPluginVersionMajor)
        : CImgBlurPlugin(handle, innerBlurPlugin(blurPlugin), innerMajorVersion(blurPlugin, majorVersion),
                         /*edgeDetectWrapper=*/ blurPlugin == eBlurPluginEdgeDetectWrapper)
    {
    }

private:
    // EdgeDetectWrapper: blurPlugin is eBlurPluginEdgeDetect, majorVersion its version 5, and edgeDetectWrapper is true
    CImgBlurPlugin(OfxImageEffectHandle handle,
                   BlurPluginEnum blurPlugin,
                   int majorVersion,
                   bool edgeDetectWrapper)
        : CImgFilterPluginHelper<CImgBlurParams, false>(handle, /*usesMask=*/false,
                                                        blurPlugin == eBlurPluginChromaBlur ? false : kSupportsComponentRemapping,
                                                        kSupportsTiles,
                                                        kSupportsMultiResolution,
                                                        kSupportsRenderScale,
                                                        kDefaultUnpremult)
        , _blurPlugin(blurPlugin)
        , _edgeDetectRMSSignFix(blurPlugin == eBlurPluginEdgeDetect && majorVersion >= kPluginVersionMajorEdgeDetect)
        , _sharpenSoftenMinMax( hasSharpenMinMax(blurPlugin, majorVersion) )
        , _erodeBlurGaussian(blurPlugin == eBlurPluginErodeBlur && majorVersion >= kPluginVersionMajorErodeBlur)
        , _lastFilter(hasFIRGaussian(blurPlugin, majorVersion) ? eFilterGaussianFIR : eFilterQuadratic)
        , _edgeDetectV5(blurPlugin == eBlurPluginEdgeDetect && majorVersion >= kPluginVersionMajorEdgeDetect)
        , _edgeDetectWrapper(edgeDetectWrapper)
        , _laplacianSizeZeroIdentity(blurPlugin == eBlurPluginLaplacian && majorVersion >= kPluginVersionMajorFIR)
        , _gpuRender( hasGPURender(blurPlugin, majorVersion) )
        , _sharpenSoftenAmount(NULL)
        , _sharpenSoftenMinimum(NULL)
        , _sharpenSoftenMaximum(NULL)
        , _size(NULL)
        , _erodeSize(NULL)
        , _erodeSize2D(NULL)
        , _erodeQuality(NULL)
        , _blurQuality(NULL)
        , _erodeBlur(NULL)
        , _uniform(NULL)
        , _orderX(NULL)
        , _orderY(NULL)
        , _bloomRatio(NULL)
        , _bloomCount(NULL)
        , _edgeExtendPremult(NULL)
        , _edgeExtendSize(NULL)
        , _edgeExtendCount(NULL)
        , _edgeExtendUnpremult(NULL)
        , _colorspace(NULL)
        , _boundary(NULL)
        , _filter(NULL)
        , _edgeDetectFilter(NULL)
        , _edgeDetectMultiChannel(NULL)
        , _edgeDetectBlur(NULL)
        , _edgeDetectErode(NULL)
        , _edgeDetectNMS(NULL)
        , _edgeDetectThreshold(NULL)
        , _edgeDetectOutput(NULL)
        , _edgeDetectNormalize(NULL)
        , _edgeDetectWrapperBlur(NULL)
        , _edgeDetectWrapperBlurQuality(NULL)
        , _expandRoD(NULL)
        , _cropToFormat(NULL)
        , _alphaThreshold(NULL)
    {
        setMaskClamp( maskClampOf(blurPlugin, majorVersion) );
        setPremultRule( ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
        if (_blurPlugin == eBlurPluginSharpen ||
            _blurPlugin == eBlurPluginSoften) {
            _sharpenSoftenAmount = fetchDoubleParam(kParamSharpenSoftenAmount);
        } else {
            assert( !paramExists(kParamSharpenSoftenAmount) );
        }
        if (_sharpenSoftenMinMax) {
            _sharpenSoftenMinimum = fetchDoubleParam(kParamSharpenSoftenMinimum);
            _sharpenSoftenMaximum = fetchDoubleParam(kParamSharpenSoftenMaximum);
            assert(_sharpenSoftenMinimum && _sharpenSoftenMaximum);
        } else {
            assert( !paramExists(kParamSharpenSoftenMinimum) && !paramExists(kParamSharpenSoftenMaximum) );
        }
        if ( hasFIRGaussian(blurPlugin, majorVersion) ) { // Blur version 5
            _blurQuality = fetchIntParam(kParamErodeQuality);
        }
        if (_erodeBlurGaussian) {
            _erodeSize2D = fetchDouble2DParam(kParamErodeSize);
            _erodeBlur  = fetchDoubleParam(kParamErodeBlur);
            _erodeQuality = fetchIntParam(kParamErodeQuality);
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            _erodeSize  = fetchDoubleParam(kParamErodeSize);
            _erodeBlur  = fetchDoubleParam(kParamErodeBlur);
        } else {
            // kParamErodeSize and kParamSize have the same value
            assert( /*!paramExists(kParamErodeSize) &&*/ !paramExists(kParamErodeBlur) );
        }
        if (blurPlugin == eBlurPluginEdgeExtend) {
            _edgeExtendPremult = fetchBooleanParam(kParamEdgeExtendPremult);
            _edgeExtendSize = fetchDoubleParam(kParamEdgeExtendSize);
            _edgeExtendCount = fetchIntParam(kParamEdgeExtendCount);
            _edgeExtendUnpremult = fetchBooleanParam(kParamEdgeExtendUnpremult);
            assert(_edgeExtendSize && _edgeExtendCount);
        } else {
            assert( !paramExists(kParamEdgeExtendPremult) && !paramExists(kParamEdgeExtendSize) && !paramExists(kParamEdgeExtendCount) && !paramExists(kParamEdgeExtendUnpremult) );
        }
        if (blurPlugin == eBlurPluginBlur ||
            blurPlugin == eBlurPluginLaplacian ||
            blurPlugin == eBlurPluginSharpen ||
            blurPlugin == eBlurPluginSoften ||
            blurPlugin == eBlurPluginChromaBlur ||
            blurPlugin == eBlurPluginBloom) { // not eBlurPluginErodeBlur, eBlurPluginEdgeExtend, eBlurPluginEdgeExtend, eBlurPluginEdgeDetect
            _size  = fetchDouble2DParam(kParamSize);
            _uniform = fetchBooleanParam(kParamUniform);
            assert(_size && _uniform);
        } else {
            // kParamErodeSize and kParamSize have the same value
            assert( /*!paramExists(kParamSize) &&*/ !paramExists(kParamUniform) );
        }
        if (blurPlugin == eBlurPluginBlur) {
            _orderX = fetchIntParam(kParamOrderX);
            _orderY = fetchIntParam(kParamOrderY);
            assert(_orderX && _orderY);
        } else {
            assert( !paramExists(kParamOrderX) && !paramExists(kParamOrderY) );
        }
        if (blurPlugin == eBlurPluginBloom) {
            _bloomRatio = fetchDoubleParam(kParamBloomRatio);
            _bloomCount = fetchIntParam(kParamBloomCount);
            assert(_bloomRatio && _bloomCount);
        } else {
            assert(!paramExists(kParamBloomRatio) && !paramExists(kParamBloomCount) );
        }
        if (blurPlugin == eBlurPluginChromaBlur) {
            _colorspace = fetchChoiceParam(kParamColorspace);
            assert(_colorspace);
        } else {
            assert( !paramExists(kParamColorspace) );
        }
        if (_blurPlugin == eBlurPluginBlur ||
            _blurPlugin == eBlurPluginBloom) {
            _boundary  = fetchChoiceParam(kParamBoundary);
            assert(_boundary);
        } else {
            assert( !paramExists(kParamBoundary) );
        }
        if (_blurPlugin == eBlurPluginEdgeDetect) {
            _edgeDetectFilter = fetchChoiceParam(kParamEdgeDetectFilter);
            _edgeDetectMultiChannel = fetchChoiceParam(kParamEdgeDetectMultiChannel);
            if (_edgeDetectWrapper) {
                // the pre-blur is two-dimensional, with its Quality
                _edgeDetectWrapperBlur = fetchDouble2DParam(kParamEdgeDetectBlur);
                _edgeDetectWrapperBlurQuality = fetchIntParam(kParamEdgeDetectWrapperBlurQuality);
                assert(_edgeDetectWrapperBlur && _edgeDetectWrapperBlurQuality);
            } else {
                _edgeDetectBlur = fetchDoubleParam(kParamEdgeDetectBlur);
                assert(_edgeDetectBlur);
            }
            _edgeDetectErode = fetchDoubleParam(kParamEdgeDetectErode);
            _edgeDetectNMS = fetchBooleanParam(kParamEdgeDetectNMS);
            _edgeDetectThreshold = fetchDoubleParam(kParamEdgeDetectThreshold);
            if ( paramExists(kParamEdgeDetectOutput) ) { // version 5
                _edgeDetectOutput = fetchChoiceParam(kParamEdgeDetectOutput);
                _edgeDetectNormalize = fetchBooleanParam(kParamEdgeDetectNormalize);
                assert(_edgeDetectNormalize);
            }
            assert(_edgeDetectFilter && _edgeDetectMultiChannel && _edgeDetectErode && _edgeDetectNMS && _edgeDetectThreshold);
            assert( (_edgeDetectOutput != NULL) == (majorVersion >= kPluginVersionMajorEdgeDetect) );
        } else {
            // kParamFilter and kParamEdgeDetectFilter have the same value
            assert( /*!paramExists(kParamEdgeDetectFilter) &&*/ !paramExists(kParamEdgeDetectMultiChannel) && !paramExists(kParamEdgeDetectBlur) && !paramExists(kParamEdgeDetectErode) && !paramExists(kParamEdgeDetectNMS) && !paramExists(kParamEdgeDetectThreshold) && !paramExists(kParamEdgeDetectOutput) );
        }
        if (_blurPlugin == eBlurPluginBlur ||
            _blurPlugin == eBlurPluginLaplacian ||
            _blurPlugin == eBlurPluginSharpen ||
            _blurPlugin == eBlurPluginSoften ||
            _blurPlugin == eBlurPluginChromaBlur ||
            _blurPlugin == eBlurPluginBloom ||
            _blurPlugin == eBlurPluginEdgeExtend) {
            _filter = fetchChoiceParam(kParamFilter);
            assert(_filter);
        } else {
            // kParamFilter and kParamEdgeDetectFilter have the same value
            assert( (_blurPlugin == eBlurPluginEdgeDetect) || !paramExists(kParamFilter) );
        }
        if (_blurPlugin == eBlurPluginBlur ||
            _blurPlugin == eBlurPluginBloom ||
            _blurPlugin == eBlurPluginErodeBlur ||
            _blurPlugin == eBlurPluginEdgeExtend ||
            _blurPlugin == eBlurPluginEdgeDetect) {
            _expandRoD = fetchBooleanParam(kParamExpandRoD);
            assert(_expandRoD);
        } else {
            assert( !paramExists(kParamExpandRoD) );
        }
        if ( paramExists(kParamCropToFormat) ) {
            _cropToFormat = fetchBooleanParam(kParamCropToFormat);
            assert(_cropToFormat);
        } else {
            assert( !paramExists(kParamCropToFormat) );
        }
        if (blurPlugin == eBlurPluginBlur || blurPlugin == eBlurPluginBloom) {
            _alphaThreshold = fetchDoubleParam(kParamAlphaThreshold);
            assert(_alphaThreshold);
        } else {
            assert( !paramExists(kParamAlphaThreshold) );
        }
        // On Natron, hide the uniform parameter if it is false and not animated,
        // since uniform scaling is easy through Natron's GUI.
        // The parameter is kept for backward compatibility.
        // Fixes https://github.com/MrKepzie/Natron/issues/1204
        if ( getImageEffectHostDescription()->isNatron &&
             _uniform &&
             !_uniform->getValue() &&
             ( _uniform->getNumKeys() == 0) ) {
            _uniform->setIsSecretAndDisabled(true);
        }
        updateEdgeDetectEnabled();
        updateQualityEnabled();
        updateGPUSupport();
    }

public:

    virtual void changedParam(const InstanceChangedArgs &args,
                              const std::string &paramName) OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgBlurParams, false>::changedParam(args, paramName);
        if ( (paramName == kParamEdgeDetectOutput) || (paramName == kParamEdgeDetectFilter) || (paramName == kParamPremult) ) {
            updateEdgeDetectEnabled();
        }
        if ( (paramName == kParamFilter) || (paramName == kParamOrderX) || (paramName == kParamOrderY) ) {
            updateQualityEnabled();
        }
        if ( (paramName == kParamFilter) || (paramName == kParamOrderX) || (paramName == kParamOrderY) ||
             (paramName == kParamBoundary) || (paramName == kParamSharpenSoftenAmount) ||
             (paramName == kParamSharpenSoftenMinimum) || (paramName == kParamSharpenSoftenMaximum) ||
             (paramName == kParamErodeBlur) ) {
            updateGPUSupport();
        }
    }

    virtual void changedClip(const InstanceChangedArgs &args,
                             const std::string &clipName) OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgBlurParams, false>::changedClip(args, clipName);
        if (clipName == kOfxImageEffectSimpleSourceClipName) {
            updateGPUSupport();
        }
    }

    // hasGPURender(): the GPU layer keeps the buffers of finished renders for reuse (OpenCL) until the next render or
    // the unload; a purge releases them
    virtual void purgeCaches() OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgBlurParams, false>::purgeCaches();
        if (_gpuRender) {
            ofxsGPUPurge();
        }
    }

    // Blur version 5: Quality is enabled only where usesQuality() can use it: the FIR Gaussian, Box, Triangle
    // and Quadratic filters, without derivatives
    void updateQualityEnabled()
    {
        if (!_blurQuality || !_filter) {
            return;
        }
        const auto filter = ofxsChoiceToEnum(_filter->getValue(), _lastFilter);
        const bool fir = filter && ( (*filter == eFilterGaussianFIR) || (*filter == eFilterBox) ||
                                     (*filter == eFilterTriangle) || (*filter == eFilterQuadratic) );
        const bool noDerivative = (!_orderX || _orderX->getValue() == 0) && (!_orderY || _orderY->getValue() == 0);
        _blurQuality->setEnabled(fir && noDerivative);
    }

    // hasGPURender(): the GPU APIs of renderGPU()
    static GPUApiSet gpuApis()
    {
        return GPUApiSet{GPUApiEnum::eGPUApiOpenCL, GPUApiEnum::eGPUApiMetal};
    }

    // The FIR family, version 5: true for the filters that renderGPU() computes: those of usesQuality() (the FIR
    // Gaussian, and the sampled Box, Triangle and Quadratic, without derivatives), with the Black or Nearest boundary;
    // the recursive Gaussians, the derivatives and the Periodic boundary render on the CPU
    static bool gpuFilter(FilterEnum filter,
                          int orderX,
                          int orderY,
                          int boundary)
    {
        const bool sampled = (filter == eFilterGaussianFIR) || (filter == eFilterBox) || (filter == eFilterTriangle) ||
                             (filter == eFilterQuadratic);

        return sampled && orderX == 0 && orderY == 0 && (boundary == 0 || boundary == 1);
    }

    // Sharpen and Soften version 5: true for the Amount, Minimum and Maximum that renderGPU() computes, finite and of
    // magnitude at most 2^20, so that only the difference of cimgBlurGPUSharpen() (CImgBlurKernels.h) can overflow;
    // larger values render on the CPU
    static bool gpuSharpenSoften(double amount,
                                 double minimum,
                                 double maximum)
    {
        constexpr double bound = 1048576.; // 2^20

        return std::abs(amount) <= bound && std::abs(minimum) <= bound && std::abs(maximum) <= bound; // false for NaN
    }

    // ErodeBlur version 5: true for remap thresholds (erodeBlurThresholds()) that setGPUOp() can convert to float:
    // t0, t1 and t1 - t0 within the float range, false for NaN. A Blur below about -1e39 makes one beyond it, and
    // renders on the CPU.
    static bool gpuThresholds(const ErodeBlurThresholds& remap)
    {
        return std::abs(remap.t0) <= FLT_MAX && std::abs(remap.t1) <= FLT_MAX &&
               std::abs(remap.t1 - remap.t0) <= FLT_MAX; // false for NaN
    }

    // ErodeBlur version 5, the instance's GPU support: a Blur of magnitude at most 1e30 keeps the thresholds (whose
    // step is less than 0.39 per unit of Blur, dilationThresholds()) far within the float range at any size;
    // renderGPU() checks them at each render (gpuThresholds())
    static bool gpuErodeBlur(double blur)
    {
        constexpr double bound = 1e30;

        return std::abs(blur) <= bound; // false for NaN
    }

    // hasGPURender(): the instance declares the GPU APIs only where renderGPU() can use them (the parameters'
    // current values and the source's components; an animated parameter is checked again at each render).
    // ErodeBlur version 5 always blurs with the FIR Gaussian and the nearest boundary, and checks only its Blur.
    void updateGPUSupport()
    {
        if (!_gpuRender) {
            return;
        }
        bool ok = true;
        if (_blurPlugin == eBlurPluginErodeBlur) {
            ok = gpuErodeBlur( _erodeBlur->getValue() );
        } else {
            const auto filter = ofxsChoiceToEnum(_filter->getValue(), _lastFilter);
            ok = filter && gpuFilter( *filter, _orderX ? _orderX->getValue() : 0, _orderY ? _orderY->getValue() : 0,
                                      _boundary ? _boundary->getValue() : 1 );
        }
        if (_sharpenSoftenMinMax) {
            ok = ok && gpuSharpenSoften( _sharpenSoftenAmount->getValue(), _sharpenSoftenMinimum->getValue(),
                                         _sharpenSoftenMaximum->getValue() );
        }
        ok = ok && ( !_srcClip || (_srcClip->getPixelComponents() != ePixelComponentXY) );
        ofxsGPUSetInstanceSupport( *this, ok ? gpuApis() : GPUApiSet() );
    }

    // Blur version 5, GPU: a pass along one axis (reducedBlurAxis(), firGaussian()): the identity, the sum at full
    // resolution (a factor of 1), or the reduction by f, the blur of the reduced line and the enlargement; weights is
    // the full kernel w(-radius ... radius), and [edgeLo, edgeHi] the pixels read along the axis (the nearest one is
    // repeated outside them, or the samples are black)
    struct GPUAxis
    {
        enum class Kind
        {
            eIdentity,
            eSum,
            eReduced,
        };

        Kind kind;
        int f;
        int radius;
        std::vector<double> weights;
        int edgeLo;
        int edgeHi;
    };

    // the GPUAxis of reducedBlurAxis() for the size s (pixels) and the Quality, on the buffer [b1, b2) along the axis,
    // with the source RoD [rod1, rod2)
    static GPUAxis gpuAxis(FilterEnum filter,
                           double s,
                           int quality,
                           int b1,
                           int b2,
                           int rod1,
                           int rod2)
    {
        GPUAxis a{GPUAxis::Kind::eIdentity, 1, 0, {}, b1, b2 - 1};
        const int f = reducedBlurFactor(s, quality);
        std::vector<double> half;
        if (filter == eFilterGaussianFIR && f <= 1) {
            // firGaussian(): the edges of the buffer
            const int radius = firGaussianRadius(s);
            if (radius == 0) {
                return a;
            }
            half = makeFirKernel(s, radius);
        } else {
            half = makeReducedKernel(filter, s, f);
            if (f <= 1 && half.size() == 1) {
                return a;
            }
            // makeReducedLine(): the source RoD within the buffer, or the whole buffer if they do not meet
            const int lo = (std::max)(b1, rod1);
            const int hi = (std::min)(b2, rod2) - 1;
            if (lo <= hi) {
                a.edgeLo = lo;
                a.edgeHi = hi;
            }
        }
        a.kind = (f > 1) ? GPUAxis::Kind::eReduced : GPUAxis::Kind::eSum;
        a.f = f;
        a.radius = static_cast<int>(half.size() - 1);
        for (int k = -a.radius; k <= a.radius; ++k) {
            a.weights.push_back( half[std::abs(k)] );
        }

        return a;
    }

    // the reduced pixels [*kOut0, *kOut1] that the enlargement by f of the pixels [o1, o2) reads (makeReducedLine())
    static void gpuReducedRange(int o1,
                                int o2,
                                int f,
                                long long* kOut0,
                                long long* kOut1)
    {
        *kOut0 = floorDiv(2LL * o1 + 1 - f, 2LL * f);
        *kOut1 = floorDiv(2LL * (o2 - 1) + 1 - f, 2LL * f) + 1;
    }

    // the pixels [*r1, *r2] along the axis that the pass reads to compute the pixels [o1, o2)
    static void gpuAxisReads(const GPUAxis& a,
                             int o1,
                             int o2,
                             int* r1,
                             int* r2)
    {
        long long lo = o1;
        long long hi = static_cast<long long>(o2) - 1;
        if (a.kind == GPUAxis::Kind::eSum) {
            lo -= a.radius;
            hi += a.radius;
        } else if (a.kind == GPUAxis::Kind::eReduced) {
            long long kOut0, kOut1;
            gpuReducedRange(o1, o2, a.f, &kOut0, &kOut1);
            lo = (kOut0 - a.radius) * a.f;
            hi = (kOut1 + a.radius) * a.f + a.f - 1;
        }
        if (a.kind != GPUAxis::Kind::eIdentity) {
            lo = (std::min)( (std::max)(lo, static_cast<long long>(a.edgeLo)), static_cast<long long>(a.edgeHi) );
            hi = (std::min)( (std::max)(hi, static_cast<long long>(a.edgeLo)), static_cast<long long>(a.edgeHi) );
        }
        *r1 = static_cast<int>(lo);
        *r2 = static_cast<int>(hi);
    }

    [[noreturn]] static void gpuFail(const char* message)
    {
        throw GPUError(kOfxStatGPURenderFailed, std::string("Blur: ") + message);
    }

    // the uploaded table of the weights w, scaled (ofxsGPUWeightTable()), and its scaleUp
    static GPUBuffer gpuWeights(GPURender& render,
                                const std::vector<double>& w,
                                float* scaleUp)
    {
        const std::optional<GPUWeightTable> t = ofxsGPUWeightTable(w);
        if (!t) {
            gpuFail("the weights can't be scaled");
        }
        *scaleUp = t->scaleUp;

        return render.upload( t->weights.data(), t->weights.size() );
    }

    // runs the pass a along axis (0: x, 1: y) of the float image in, for the pixels out; returns the float result
    static GPUBuffer gpuRunAxis(GPURender& render,
                                const GPUAxis& a,
                                int axis,
                                const GPUBuffer& in,
                                const OfxRectI& out,
                                int nComponents,
                                int procMask,
                                bool neumann)
    {
        const GPUBuffer result = render.scratch(out, nComponents);
        CImgBlurGPUPassParams p;
        std::memset( &p, 0, sizeof(p) );
        p.srcDesc = in.desc();
        p.dstDesc = result.desc();
        p.axis = axis;
        p.radius = a.radius;
        p.f = a.f;
        p.edge = neumann ? OFXS_GPU_EDGE_NEAREST : OFXS_GPU_EDGE_BLACK;
        p.edgeLo = a.edgeLo;
        p.edgeHi = a.edgeHi;
        p.procMask = procMask;
        // the kernels' fast paths index in 32 bits when every buffer of the pass is small enough
        auto fits32 = [](const GPUBuffer& b) {
                          const OfxsGPUImageDesc& d = b.desc();

                          return static_cast<long long>(d.y2 - d.y1) * d.rowStride < (1LL << 31);
                      };
        p.idx32 = (fits32(in) && fits32(result)) ? 1 : 0;
        if (a.kind == GPUAxis::Kind::eSum) {
            const GPUBuffer w = gpuWeights(render, a.weights, &p.scaleUp);
            render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUSum", p, { in, w, ofxsGPUOutput(result) }, out );

            return result;
        }
        assert(a.kind == GPUAxis::Kind::eReduced);
        // the enlargement's table is 2 f pairs
        if (a.f > (1 << 20)) {
            gpuFail("the reduction factor is too large");
        }
        const int o1 = (axis == 0) ? out.x1 : out.y1;
        const int o2 = (axis == 0) ? out.x2 : out.y2;
        long long kOut0, kOut1;
        gpuReducedRange(o1, o2, a.f, &kOut0, &kOut1);
        const long long kNeed0 = kOut0 - a.radius;
        const long long kNeed1 = kOut1 + a.radius;
        auto reducedRect = [&](long long k1, long long k2) {
                               OfxRectI r = out;
                               ( (axis == 0) ? r.x1 : r.y1 ) = static_cast<int>(k1);
                               ( (axis == 0) ? r.x2 : r.y2 ) = static_cast<int>(k2 + 1);

                               return r;
                           };
        const OfxRectI lowRect = reducedRect(kNeed0, kNeed1);
        const OfxRectI blurredRect = reducedRect(kOut0, kOut1);
        const GPUBuffer lowHi = render.scratch(lowRect, nComponents);
        const GPUBuffer lowLo = render.scratch(lowRect, nComponents);
        const GPUBuffer blurredHi = render.scratch(blurredRect, nComponents);
        const GPUBuffer blurredLo = render.scratch(blurredRect, nComponents);
        p.idx32 = (p.idx32 && fits32(lowHi) && fits32(blurredHi)) ? 1 : 0;
        // reduceLine(): the mean of the f samples, each of weight 1/f
        {
            const std::optional<GPUWeightTable> t = ofxsGPUWeightTable( std::vector<double>(a.f, 1. / a.f) );
            if (!t) {
                gpuFail("the weights can't be scaled");
            }
            CImgBlurGPUPassParams r = p;
            r.dstDesc = lowHi.desc();
            r.scaleUp = t->scaleUp;
            r.wHi = t->weights[0].hi;
            r.wLo = t->weights[0].lo;
            render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUReduce", r, { in, ofxsGPUOutput(lowHi), ofxsGPUOutput(lowLo) },
                           lowRect );
        }
        // blurReducedLine()
        {
            CImgBlurGPUPassParams b = p;
            b.srcDesc = lowHi.desc();
            b.dstDesc = blurredHi.desc();
            const GPUBuffer w = gpuWeights(render, a.weights, &b.scaleUp);
            render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUBlurReduced", b,
                           { lowHi, lowLo, w, ofxsGPUOutput(blurredHi), ofxsGPUOutput(blurredLo) }, blurredRect );
        }
        // enlargeLine(): for the remainder r of 2 X + 1 - f modulo 2 f, the weights 1 - r/(2f) and r/(2f), scaled by 1/2
        {
            std::vector<OfxsGPUWeight> pairs;
            pairs.reserve(4 * a.f);
            for (int r = 0; r < 2 * a.f; ++r) {
                const double frac = static_cast<double>(r) / (2. * a.f);
                pairs.push_back( ofxsGPUSplitWeight(1. - frac, 1) );
                pairs.push_back( ofxsGPUSplitWeight(frac, 1) );
            }
            const GPUBuffer w = render.upload( pairs.data(), pairs.size() );
            CImgBlurGPUPassParams e = p;
            e.srcDesc = blurredHi.desc();
            e.scaleUp = 2.f;
            render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUEnlarge", e, { blurredHi, blurredLo, w, ofxsGPUOutput(result) },
                           out );
        }

        return result;
    }

    // hasGPURender() on the GPU (SupportExt/doc/gpu-layer.md, CImgBlur.md section 10): the steps of
    // CImgFilterPluginHelper::render() (the temporary image, unpremultiplied, then the processed channels, then the
    // premult, mask and mix) and of render() (the blur along x, then along y, then Laplacian's difference, Sharpen's
    // and Soften's change, ErodeBlur's remap or the Alpha Threshold), for the filters of gpuFilter(). Throws a
    // GPUError, and the host renders on the CPU, where the parameters or the images need the CPU.
    virtual void renderGPU(const RenderArguments &args) OVERRIDE FINAL
    {
        const GPUApiEnum api = ofxsGPUApiFromArgs(args);
        if (!_gpuRender || api == GPUApiEnum::eGPUApiNone) {
            gpuFail("this plug-in renders on the CPU");
        }
        const double time = args.time;
        const OfxRectI& renderWindow = args.renderWindow;
        auto_ptr<Image> dst( _dstClip->fetchImage(time) );
        if ( !dst.get() ) {
            throwSuiteStatusException(kOfxStatFailed);
        }
        auto_ptr<const Image> src( ( _srcClip && _srcClip->isConnected() ) ? _srcClip->fetchImage(time) : 0 );
        const PixelComponentEnum components = dst->getPixelComponents();
        const int n = dst->getPixelComponentCount();
        if ( !src.get() || (dst->getPixelDepth() != eBitDepthFloat) || (src->getPixelDepth() != eBitDepthFloat) ||
             (src->getPixelComponents() != components) || (components == ePixelComponentXY) || (n < 1) || (n > 4) ) {
            gpuFail("no source, or images that the CPU render handles");
        }
        CImgBlurParams params{};
        getValuesAtTime(time, params);
        const bool erodeBlur = (_blurPlugin == eBlurPluginErodeBlur); // version 5: erodeBlurStage()
        // ErodeBlur: the remap thresholds of erodeBlurStage() (none for sizes 0, which skip the remap)
        ErodeBlurThresholds remap{0., 0.};
        if (erodeBlur) {
            const ErodeBlurGeometry g = erodeGeometry(params, args.renderScale);
            if (g.radius() > 0.) {
                remap = erodeBlurThresholds(g.radius(), params.erodeBlur, g.erode);
            }
        }
        if ( params.unknownChoice || ( erodeBlur && !gpuThresholds(remap) ) ||
             ( !erodeBlur && ( !usesQuality(params) ||
                               !gpuFilter(params.filter, params.orderX, params.orderY, params.boundary_i) ) ) ||
             ( _sharpenSoftenMinMax &&
               !gpuSharpenSoften(params.sharpenSoftenAmount, params.sharpenSoftenMinimum, params.sharpenSoftenMaximum) ) ) {
            gpuFail("parameters that render on the CPU");
        }
        assert(_supportsComponentRemapping && _supportsTiles);
        bool processR = true, processG = true, processB = true, processA = true;
        if (_processR) {
            _processR->getValueAtTime(time, processR);
            _processG->getValueAtTime(time, processG);
            _processB->getValueAtTime(time, processB);
            _processA->getValueAtTime(time, processA);
        }
        bool premult = _premult ? _premult->getValueAtTime(time) : false;
        if (!processR && !processG && !processB) {
            premult = false;
        }
        const double mix = _mix->getValueAtTime(time);
        const bool maskInvert = _maskInvert->getValueAtTime(time);
        const bool doMasking = ( ( !_maskApply || _maskApply->getValueAtTime(time) ) && _maskClip && _maskClip->isConnected() );
        auto_ptr<const Image> mask(doMasking ? _maskClip->fetchImage(time) : 0);
        if ( mask.get() && (mask->getPixelDepth() != eBitDepthFloat) ) {
            gpuFail("a mask that the CPU render handles");
        }
        if ( premultAlphaLeftOut(time, false) ) {
            processA = false;
        }
        const bool neumann = (params.boundary_i == 1);

        const GPUImage gSrc( src.get() );
        const GPUImage gDst( dst.get() );
        const GPUImage gMask( mask.get() );
        GPURender render(api, args);
        OfxsGPUCopyParams cp;
        std::memset( &cp, 0, sizeof(cp) );
        cp.origDesc = gSrc.desc();
        cp.maskDesc = gMask.desc();
        cp.dstDesc = gDst.desc();
        cp.mm.premult = (premult && n == 4) ? 1 : 0;
        cp.mm.premultChannel = 3;
        cp.mm.premultInvert = (premult && _premultInvert && _premultInvert->getValueAtTime(time)) ? 1 : 0;
        cp.mm.premultRule = static_cast<int>(_premultRule);
        cp.mm.domask = doMasking ? 1 : 0;
        cp.mm.maskInvert = maskInvert ? 1 : 0;
        cp.mm.maskFringe = (_maskFringe && _maskFringe->getValueAtTime(time)) ? 1 : 0;
        cp.mm.maskClamp = static_cast<int>(_maskClamp);
        cp.mm.mixClamp = OFXS_GPU_MIX_CLAMP;
        cp.mm.mix = static_cast<float>(mix);
        if (ofxsMixClamped(mix, MixClampEnum::eMixClamp) == 0.) {
            // no processing: the source as it is, black outside its bounds (render()'s copy outside processWindow)
            cp.srcDesc = gSrc.desc();
            cp.srcBoundary = 0;
            cp.mm.premult = 0;
            cp.mm.premultInvert = 0;
            cp.mm.domask = 0;
            cp.mm.mix = 1.f;
            render.launch( GPUKernels::CImgBlurKernels, "ofxsGPUCopyMaskMix", cp, { gSrc, gSrc, gMask, ofxsGPUOutput(gDst) },
                           renderWindow );

            return;
        }
        // the buffer of the CPU render, srcRoI (getRoI(), within the output's RoD), and the source RoD
        OfxRectI dstRoD, srcRoD, buffer;
        Coords::toPixelEnclosing(_dstClip->getRegionOfDefinition(time), args.renderScale, _dstClip->getPixelAspectRatio(), &dstRoD);
        Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(time), args.renderScale, _srcClip->getPixelAspectRatio(), &srcRoD);
        getRoI(renderWindow, args.renderScale, params, &buffer);
        OfxRectI window; // the pixels of renderWindow that the CPU's temporary image has
        if ( !Coords::rectIntersection(buffer, dstRoD, &buffer) || !Coords::rectIntersection(renderWindow, buffer, &window) ) {
            gpuFail("an empty buffer");
        }
        // the processed channels (render()'s cimg), and the alpha of the Alpha Threshold
        const int procMask = (n == 1) ? (processA ? 1 : 0)
                             : ( (processR ? 1 : 0) | (processG ? 2 : 0) | (processB ? 4 : 0) | ( (processA && n == 4) ? 8 : 0 ) );
        const bool hasAlpha = renderHasAlphaChannel(n, processA);
        // 1- the temporary image, unpremultiplied
        const GPUBuffer tmp = render.scratch(buffer, n);
        {
            CImgBlurGPUPrepareParams pp;
            std::memset( &pp, 0, sizeof(pp) );
            pp.srcDesc = gSrc.desc();
            pp.dstDesc = tmp.desc();
            pp.edge = neumann ? OFXS_GPU_EDGE_NEAREST : OFXS_GPU_EDGE_BLACK;
            pp.premult = cp.mm.premult;
            pp.premultInvert = cp.mm.premultInvert;
            pp.premultRule = cp.mm.premultRule;
            render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUPrepare", pp, { gSrc, ofxsGPUOutput(tmp) }, buffer );
        }
        // 2- the blur (render(), blurStage(); ErodeBlur: erodeBlurStage()): skipped, with no Alpha Threshold, for a FIR
        // Gaussian too small to blur (except in Laplacian: blurIsSkipped()), and in ErodeBlur for sizes 0
        const OfxPointD size = blurSizes(params, args.renderScale);
        const bool blurs = (procMask != 0) &&
                           ( erodeBlur ? (size.x > 0. || size.y > 0.) :
                             !blurIsSkipped(params.filter, size.x, params.orderX, size.y, params.orderY, 1.) );
        const int quality = erodeBlur ? params.erodeQuality : params.quality;
        CImgBlurGPUFinishParams fp;
        std::memset( &fp, 0, sizeof(fp) );
        fp.tmpDesc = tmp.desc();
        fp.thresholdChannel = -1;
        fp.procMask = blurs ? procMask : 0;
        fp.op = CIMG_BLUR_GPU_OP_BLUR;
        if (blurs) {
            setGPUOp(params, remap, fp);
        }
        OfxRectI yIn = window; // the rows of the x pass's output that the y pass reads
        GPUAxis ax{GPUAxis::Kind::eIdentity, 1, 0, {}, 0, 0};
        GPUAxis ay = ax;
        if ( blurs && ( (size.x > 0.) || (size.y > 0.) ) ) {
            // reducedBlur() (with sizes of 0, CImg's box filter of the sampled filters is the identity)
            ax = gpuAxis(params.filter, size.x, quality, buffer.x1, buffer.x2, srcRoD.x1, srcRoD.x2);
            ay = gpuAxis(params.filter, size.y, quality, buffer.y1, buffer.y2, srcRoD.y1, srcRoD.y2);
            int r1, r2;
            gpuAxisReads(ay, window.y1, window.y2, &r1, &r2);
            yIn.y1 = r1;
            yIn.y2 = r2 + 1;
        }
        std::optional<GPUBuffer> xOut;
        if (ax.kind != GPUAxis::Kind::eIdentity) {
            xOut = gpuRunAxis(render, ax, 0, tmp, yIn, n, procMask, neumann);
        }
        const GPUBuffer& xImage = xOut ? *xOut : tmp;
        std::optional<GPUBuffer> yOut;
        if (ay.kind != GPUAxis::Kind::eIdentity) {
            yOut = gpuRunAxis(render, ay, 1, xImage, window, n, procMask, neumann);
        }
        const GPUBuffer& blurred = yOut ? *yOut : xImage;
        fp.srcDesc = blurred.desc();
        if ( blurs && thresholdsAlpha(params, hasAlpha) ) {
            // alpha < the double threshold, in float: alpha < the smallest float not below it
            float t = static_cast<float>(params.alphaThreshold);
            if (static_cast<double>(t) < params.alphaThreshold) {
                t = std::nextafter( t, std::numeric_limits<float>::infinity() );
            }
            fp.thresholdChannel = (n == 1) ? 0 : 3;
            fp.threshold = t;
        }
        // 3- the processed channels into the temporary image, over the window, then 4- premult, mask and mix
        // (createTmpToDstCopier()) over the render window: black outside the window
        fp.origDesc = gSrc.desc();
        fp.maskDesc = gMask.desc();
        fp.dstDesc = gDst.desc();
        fp.finish.x1 = window.x1;
        fp.finish.y1 = window.y1;
        fp.finish.x2 = window.x2;
        fp.finish.y2 = window.y2;
        fp.mm = cp.mm;
        render.launch( GPUKernels::CImgBlurKernels, "cimgBlurGPUFinishMaskMix", fp,
                       { blurred, tmp, gSrc, gMask, ofxsGPUOutput(gDst) }, renderWindow );
    } // renderGPU

    // renderGPU(): what render() makes of the blurred channels (CImgBlurGPUFinishParams.op), with its parameters
    // computed in double as render() computes them; remap is ErodeBlur's thresholds, within the float range
    // (gpuThresholds())
    void setGPUOp(const CImgBlurParams& params,
                  const ErodeBlurThresholds& remap,
                  CImgBlurGPUFinishParams& fp) const
    {
        if (_blurPlugin == eBlurPluginLaplacian) {
            if ( !laplacianIsIdentity(params) ) {
                fp.op = CIMG_BLUR_GPU_OP_LAPLACIAN;
            }
        } else if (_sharpenSoftenMinMax) {
            fp.op = CIMG_BLUR_GPU_OP_SHARPEN; // cimgBlurGPUSharpen()
            const OfxsGPUWeight amount = ofxsGPUSplitWeight(params.sharpenSoftenAmount, 0);
            const OfxsGPUWeight minimum = ofxsGPUSplitWeight(params.sharpenSoftenMinimum, 0);
            const OfxsGPUWeight maximum = ofxsGPUSplitWeight(params.sharpenSoftenMaximum, 0);
            fp.amountHi = amount.hi;
            fp.amountLo = amount.lo;
            fp.minimumHi = minimum.hi;
            fp.minimumLo = minimum.lo;
            fp.maximumHi = maximum.hi;
            fp.maximumLo = maximum.lo;
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            // erodeBlurStage(): the thresholds of erodeBlurRemap() with stepIfCrossed
            fp.op = CIMG_BLUR_GPU_OP_REMAP;
            float t0 = static_cast<float>(remap.t0);
            if (static_cast<double>(t0) < remap.t0) {
                t0 = std::nextafter( t0, std::numeric_limits<float>::infinity() );
            }
            float t1 = static_cast<float>(remap.t1);
            if (static_cast<double>(t1) > remap.t1) {
                t1 = std::nextafter( t1, -std::numeric_limits<float>::infinity() );
            }
            fp.t0Above = t0;
            fp.t1Below = t1;
            fp.crossed = (remap.t1 <= remap.t0) ? 1 : 0;
            // t0 = hi + mid + lo exactly (each difference is exact in double)
            fp.t0Hi = static_cast<float>(remap.t0);
            const double r1 = remap.t0 - fp.t0Hi;
            fp.t0Mid = static_cast<float>(r1);
            fp.t0Lo = static_cast<float>(r1 - fp.t0Mid);
            const OfxsGPUWeight range = ofxsGPUSplitWeight(remap.t1 - remap.t0, 0);
            fp.rangeHi = range.hi;
            fp.rangeLo = range.lo;
        }
    }

    // EdgeDetect version 5: the Alpha output changes neither the colours nor the RoD, so the
    // (un)premultiplication and Expand RoD are disabled; Normalize is only for Sobel and Prewitt
    // (the other filters are normalized)
    void updateEdgeDetectEnabled()
    {
        if (!_edgeDetectOutput) {
            return;
        }
        if (_edgeDetectNormalize && _edgeDetectFilter) {
            const int filter = _edgeDetectFilter->getValue();
            _edgeDetectNormalize->setEnabled(filter == eEdgeDetectFilterSobel || filter == eEdgeDetectFilterPrewitt);
        }
        if (_edgeDetectWrapperBlurQuality && _edgeDetectFilter) {
            const auto filter = ofxsChoiceToEnum(_edgeDetectFilter->getValue(), eEdgeDetectFilterPrewitt);
            _edgeDetectWrapperBlurQuality->setEnabled( filter && edgeDetectFilterIs3x3(*filter) );
        }
        const bool outputAlpha = (_edgeDetectOutput->getValue() == eEdgeDetectOutputAlpha);
        if (_premult) {
            _premult->setEnabled(!outputAlpha);
        }
        if (_premultChannel) {
            _premultChannel->setEnabled(!outputAlpha);
        }
        if ( _processA && _premult && (_premultRule == PremultRuleEnum::ePremultRuleReference) ) {
            // A is greyed out while (Un)premult is checked (setPremultRule()), except with the Alpha output, which
            // ignores (Un)premult and reads A (edgeDetectAlphaIsInput)
            _processA->setEnabled( outputAlpha || !_premult->getValue() );
        }
        if (_expandRoD) {
            _expandRoD->setEnabled(!outputAlpha);
        }
    }

    virtual void getValuesAtTime(double time,
                                 CImgBlurParams& params) OVERRIDE FINAL
    {
        assert(_blurPlugin == eBlurPluginBlur ||
               _blurPlugin == eBlurPluginLaplacian ||
               _blurPlugin == eBlurPluginSharpen ||
               _blurPlugin == eBlurPluginSoften ||
               _blurPlugin == eBlurPluginChromaBlur ||
               _blurPlugin == eBlurPluginBloom ||
               _blurPlugin == eBlurPluginErodeBlur ||
               _blurPlugin == eBlurPluginEdgeExtend ||
               _blurPlugin == eBlurPluginEdgeDetect);

        if (_blurPlugin == eBlurPluginSharpen) {
            params.sharpenSoftenAmount = _sharpenSoftenAmount->getValueAtTime(time);
        } else if (_blurPlugin == eBlurPluginSoften) {
            params.sharpenSoftenAmount = -_sharpenSoftenAmount->getValueAtTime(time);
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeExtend ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            assert(!_sharpenSoftenAmount);
            params.sharpenSoftenAmount = 0.;
        }
        // version 5 of Sharpen and Soften; the earlier versions do not reduce or clamp the difference
        params.sharpenSoftenMinimum = _sharpenSoftenMinimum ? _sharpenSoftenMinimum->getValueAtTime(time) : 0.;
        params.sharpenSoftenMaximum = _sharpenSoftenMaximum ? _sharpenSoftenMaximum->getValueAtTime(time) : DBL_MAX;

        params.erodeSizeX = params.erodeSizeY = 0.;
        params.erodeQuality = kParamErodeQualityDefault;
        params.quality = _blurQuality ? (std::max)(0, _blurQuality->getValueAtTime(time)) : -1;
        if (_erodeBlurGaussian) {
            // version 5: the signed sizes (see erodeBlurGeometry()); sizex and sizey, their absolute
            // values (sizex divided by the PAR below), are not used
            _erodeSize2D->getValueAtTime(time, params.erodeSizeX, params.erodeSizeY);
            params.erodeSize = 0.;
            params.erodeBlur = _erodeBlur->getValueAtTime(time);
            params.erodeQuality = _erodeQuality->getValueAtTime(time);
            assert(!_size && !_uniform);
            params.sizex = std::abs(params.erodeSizeX);
            params.sizey = std::abs(params.erodeSizeY);
            assert(!_edgeExtendPremult && !_edgeExtendSize);
            params.edgeExtendPremult = false;
            params.edgeExtendUnpremult = false;
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            params.erodeSize = _erodeSize->getValueAtTime(time);
            params.erodeBlur = _erodeBlur->getValueAtTime(time);
            assert(!_size && !_uniform);
            // version 4: the triangle filter width
            params.sizey = params.sizex = 2. * std::abs(params.erodeSize);
            assert(!_edgeExtendPremult && !_edgeExtendSize);
            params.edgeExtendPremult = false;
            params.edgeExtendUnpremult = false;
        } else if (_blurPlugin == eBlurPluginEdgeDetect) {
            assert(!_erodeSize && !_erodeBlur);
            // EdgeDetectWrapper: the post-erosion of ErodeBlur 5 (erodeBlurStage()), with Blur 0 and Quality 15,
            // instead of EdgeDetect's own erosion
            params.erodeSize = _edgeDetectWrapper ? 0. : _edgeDetectErode->getValueAtTime(time);
            if (_edgeDetectWrapper) {
                params.erodeSizeX = params.erodeSizeY = _edgeDetectErode->getValueAtTime(time);
            }
            params.erodeBlur = 0.;
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginEdgeExtend);
            assert(!_erodeSize && !_erodeBlur);
            params.erodeSize = 0.;
            params.erodeBlur = 0.;
        }
        if (_blurPlugin == eBlurPluginEdgeExtend) {
            params.edgeExtendPremult = _edgeExtendPremult->getValueAtTime(time);
            params.edgeExtendSize = (std::max)( 0., _edgeExtendSize->getValueAtTime(time) );
            params.edgeExtendUnpremult = _edgeExtendUnpremult->getValueAtTime(time);
            params.count = (std::max)( 1, _edgeExtendCount->getValueAtTime(time) );
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            assert(!_edgeExtendPremult && !_edgeExtendSize);
            params.edgeExtendPremult = false;
            params.edgeExtendSize = 0.;
            params.edgeExtendUnpremult = false;
        }

        if (_blurPlugin == eBlurPluginEdgeExtend) {
            params.sizey = params.sizex = params.edgeExtendSize; // used for RoD/RoI
        } else if (_blurPlugin == eBlurPluginEdgeDetect) {
            if (_edgeDetectWrapper) {
                // the detector's derivative filter or the pre-blur: see the end of getValuesAtTime()
                _edgeDetectWrapperBlur->getValueAtTime(time, params.sizex, params.sizey);
                // a negative size is its magnitude, as BlurCImg's (hard range -1000..1000)
                params.sizex = std::abs(params.sizex);
                params.sizey = std::abs(params.sizey);
            } else {
                params.sizey = params.sizex = _edgeDetectBlur->getValueAtTime(time);
            }
        } else if (_blurPlugin != eBlurPluginErodeBlur) {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom);

            _size->getValueAtTime(time, params.sizex, params.sizey);
            // a negative size is its magnitude, as in the reference (hard range -1000..1000)
            params.sizex = std::abs(params.sizex);
            params.sizey = std::abs(params.sizey);
            bool uniform = _uniform->getValueAtTime(time);
            if (uniform) {
                params.sizey = params.sizex;
            }
        }
        // a PAR that is not > 0 (or a disconnected Source) is 1
        params.par = Coords::parOrOne( (_srcClip && _srcClip->isConnected()) ? _srcClip->getPixelAspectRatio() : 0. );
        params.sizex /= params.par;
        if (_blurPlugin == eBlurPluginBlur) {
            params.orderX = (std::max)( 0, _orderX->getValueAtTime(time) );
            params.orderY = (std::max)( 0, _orderY->getValueAtTime(time) );
        } else {
            assert(_blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeExtend ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            assert(!_orderX && !_orderY);
            params.orderX = params.orderY = 0;
        }

        if (_blurPlugin == eBlurPluginBloom) {
            params.bloomRatio = _bloomRatio->getValueAtTime(time);
            params.count = (std::max)( 1, _bloomCount->getValueAtTime(time) );
            if (params.bloomRatio <= 1.) {
                params.count = 1;
            }
            if (params.count == 1) {
                params.bloomRatio = 1.;
            }
        } else if (_blurPlugin == eBlurPluginEdgeExtend) {
            assert(!_bloomRatio && !_bloomCount);
            params.bloomRatio = 1.;
            //params.count = ; // defined above
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            assert(!_bloomRatio && !_bloomCount);
            params.bloomRatio = 1.;
            params.count = 1;
        }
        if (_blurPlugin == eBlurPluginChromaBlur) {
            // here and below, a value that is not an option (a corrupt project, a buggy host) is the default of
            // the version, and fails the render (#499)
            const auto colorspace = ofxsChoiceToEnum(_colorspace->getValueAtTime(time), eColorspaceACESAP1);
            params.colorspace = colorspace.value_or(eColorspaceRec709);
            if (!colorspace) {
                params.unknownChoice = "Unknown colorspace";
            }
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeExtend ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            params.colorspace = eColorspaceRec709;
        }
        if (_blurPlugin == eBlurPluginBlur ||
            _blurPlugin == eBlurPluginBloom) {
            params.boundary_i = _boundary->getValueAtTime(time);
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            assert(!_boundary);
            params.boundary_i = _erodeBlurGaussian ? 1 : 0; // version 5: nearest; version 4: black
        } else {
            assert(_blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginEdgeExtend ||
                   _blurPlugin == eBlurPluginEdgeDetect);
            assert(!_boundary);
            params.boundary_i = 1; // nearest
        }
        if (_blurPlugin == eBlurPluginEdgeDetect) {
            const auto edgeDetectFilter = ofxsChoiceToEnum(_edgeDetectFilter->getValueAtTime(time), eEdgeDetectFilterPrewitt);
            params.edgeDetectFilter = edgeDetectFilter.value_or(_edgeDetectV5 ? kParamEdgeDetectFilterDefault : kParamEdgeDetectFilterDefaultV4);
            if (!edgeDetectFilter) {
                params.unknownChoice = "Unknown filter";
            }
            // set params.orderX, orderY, filter for RoD computation
            assert(!_orderX && !_orderY);
            params.orderX = params.orderY = 1;
            assert(!_filter);
            switch (params.edgeDetectFilter) {
                case eEdgeDetectFilterSimple:
                case eEdgeDetectFilterSobel:
                case eEdgeDetectFilterRotationInvariant:
                case eEdgeDetectFilterPrewitt:
                    params.filter = eFilterGaussian;
                    break;
                case eEdgeDetectFilterQuasiGaussian:
                    params.filter = eFilterQuasiGaussian;
                    break;
                case eEdgeDetectFilterGaussian:
                    params.filter = eFilterGaussian;
                    break;
                case eEdgeDetectFilterBox:
                    params.filter = eFilterBox;
                    break;
                case eEdgeDetectFilterTriangle:
                    params.filter = eFilterTriangle;
                    break;
                case eEdgeDetectFilterQuadratic:
                    params.filter = eFilterQuadratic;
                    break;
            }
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            assert(!_filter);
            params.filter = _erodeBlurGaussian ? eFilterGaussianFIR : eFilterTriangle;
            assert(!_edgeDetectFilter && !_edgeDetectMultiChannel);
            params.edgeDetectFilter = eEdgeDetectFilterSimple;
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginEdgeExtend);

            const auto filter = ofxsChoiceToEnum(_filter->getValueAtTime(time), _lastFilter);
            params.filter = filter.value_or(kParamFilterDefault);
            if (!filter) {
                params.unknownChoice = "Unknown filter";
            }
            assert(!_edgeDetectFilter && !_edgeDetectMultiChannel);
            params.edgeDetectFilter = eEdgeDetectFilterSimple;
            params.edgeDetectMultiChannel = eEdgeDetectMultiChannelSeparate;
        }
        if (_blurPlugin == eBlurPluginBlur ||
            _blurPlugin == eBlurPluginBloom ||
            _blurPlugin == eBlurPluginErodeBlur ||
            _blurPlugin == eBlurPluginEdgeExtend ||
            _blurPlugin == eBlurPluginEdgeDetect) {
            params.expandRoD = _expandRoD->getValueAtTime(time);
        } else {
            assert(_blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur);
            params.expandRoD = false;
        }
        if (_blurPlugin == eBlurPluginEdgeDetect) {
            const auto multiChannel = ofxsChoiceToEnum(_edgeDetectMultiChannel->getValueAtTime(time),
                                                       _edgeDetectV5 ? eEdgeDetectMultiChannelSum : eEdgeDetectMultiChannelTensor);
            params.edgeDetectMultiChannel = multiChannel.value_or(_edgeDetectV5 ? kParamEdgeDetectMultiChannelDefault :
                                                                  kParamEdgeDetectMultiChannelDefaultV4);
            if (!multiChannel) {
                params.unknownChoice = "Unknown multichannel operation";
            }
            // _edgeDetectErode already used as params.erodeSize
            // _edgeDetectBlur already used for params.sizex/y
            params.edgeDetectNMS = _edgeDetectNMS->getValueAtTime(time);
            params.edgeDetectThreshold = _edgeDetectThreshold->getValueAtTime(time);
            const std::optional<EdgeDetectOutputEnum> edgeDetectOutput =
                _edgeDetectOutput ? ofxsChoiceToEnum(_edgeDetectOutput->getValueAtTime(time), eEdgeDetectOutputAlpha) :
                std::optional<EdgeDetectOutputEnum>(eEdgeDetectOutputProcessed);
            if (!edgeDetectOutput) {
                params.unknownChoice = "Unknown output";
            }
            params.edgeDetectOutputAlpha = (edgeDetectOutput.value_or(eEdgeDetectOutputAlpha) == eEdgeDetectOutputAlpha);
            params.edgeDetectAlphaIsInput = !_processA || _processA->getValueAtTime(time);
            // version 4 always normalizes the Sobel and Prewitt kernels
            params.edgeDetectNormalize = !_edgeDetectNormalize || _edgeDetectNormalize->getValueAtTime(time);
            if (params.edgeDetectOutputAlpha) {
                // the colours are kept (as they are outside the source RoD), and the matte is 0
                // outside the source RoD: no expansion
                params.expandRoD = false;
            }
        } else {
            assert(_blurPlugin == eBlurPluginBlur ||
                   _blurPlugin == eBlurPluginLaplacian ||
                   _blurPlugin == eBlurPluginSharpen ||
                   _blurPlugin == eBlurPluginSoften ||
                   _blurPlugin == eBlurPluginChromaBlur ||
                   _blurPlugin == eBlurPluginBloom ||
                   _blurPlugin == eBlurPluginErodeBlur ||
                   _blurPlugin == eBlurPluginEdgeExtend);
            params.edgeDetectMultiChannel = eEdgeDetectMultiChannelSeparate;
            params.edgeDetectNMS = false;
            params.edgeDetectThreshold = 0.;
            params.edgeDetectOutputAlpha = false;
            params.edgeDetectAlphaIsInput = false;
            params.edgeDetectNormalize = false;
        }

        params.cropToFormat = _cropToFormat ? _cropToFormat->getValueAtTime(time) : false;
        params.alphaThreshold = _alphaThreshold ? _alphaThreshold->getValueAtTime(time) : 0.;

        // EdgeDetectWrapper: with the 3x3 detectors, the blur size is that of the pre-blur (blurStage(), Blur 5's
        // FIR Gaussian with the Quality); with the others, as in EdgeDetect, that of their derivative filter
        params.preBlurX = params.preBlurY = 0.;
        params.preBlurQuality = kParamBlurQualityDefault;
        if ( _edgeDetectWrapper && edgeDetectFilterIs3x3(params.edgeDetectFilter) ) {
            params.preBlurX = params.sizex; // divided by the PAR
            params.preBlurY = params.sizey;
            params.sizex = params.sizey = 0.;
            params.preBlurQuality = (std::max)( 0, _edgeDetectWrapperBlurQuality->getValueAtTime(time) );
        }
    }

    // EdgeDetect: true for the detectors that compute the gradient with a 3x3 kernel (after a Gaussian pre-blur),
    // false for those that compute it with a derivative filter of the blur size
    static bool edgeDetectFilterIs3x3(EdgeDetectFilterEnum filter)
    {
        return filter == eEdgeDetectFilterSimple || filter == eEdgeDetectFilterSobel ||
               filter == eEdgeDetectFilterRotationInvariant || filter == eEdgeDetectFilterPrewitt;
    }

    // EdgeDetectWrapper: the parameters of the pre-blur, as those of Blur version 5 with the FIR Gaussian filter,
    // the Quality and the nearest pixel repeated outside the image (blurStage())
    static CImgBlurParams preBlurParams(const CImgBlurParams& params)
    {
        CImgBlurParams b = params;
        b.filter = eFilterGaussianFIR;
        b.orderX = b.orderY = 0;
        b.quality = params.preBlurQuality;
        b.boundary_i = 1;
        b.sizex = params.preBlurX;
        b.sizey = params.preBlurY;

        return b;
    }

    // EdgeDetectWrapper: the margin, in pixels, that the pre-blur and the post-erosion read around a pixel (and
    // spread it), beyond those of EdgeDetect
    static OfxPointI edgeDetectWrapperMargin(const CImgBlurParams& params,
                                             const OfxPointD& renderScale)
    {
        const CImgBlurParams b = preBlurParams(params);
        const double bx = renderScale.x * b.sizex;
        const double by = renderScale.y * b.sizey;
        const ErodeBlurGeometry g = erodeGeometry(params, renderScale);

        return { ( (bx > 0.) ? gaussianMargin(b, bx) : 0 ) + erodeBlurMargin(g.sx, params),
                 ( (by > 0.) ? gaussianMargin(b, by) : 0 ) + erodeBlurMargin(g.sy, params) };
    }

    // Blur version 5, with the Quality (usesQuality()): *dstRoD is srcRoD expanded by the true reach of the
    // blur of sizes sx, sy (reducedBlurReach()); the RoI reads more (sampledBlurMargin(), gaussianMargin())
    static void expandRoDWithQuality(const OfxRectI& srcRoD,
                                     const CImgBlurParams& params,
                                     double sx,
                                     double sy,
                                     OfxRectI* dstRoD)
    {
        const int fx = blurQualityFactor(params, sx);
        const int fy = blurQualityFactor(params, sy);
        reducedBlurReach(srcRoD.x1, srcRoD.x2, fx, reducedKernelRadius(params.filter, sx, fx), &dstRoD->x1, &dstRoD->x2);
        reducedBlurReach(srcRoD.y1, srcRoD.y2, fy, reducedKernelRadius(params.filter, sy, fy), &dstRoD->y1, &dstRoD->y2);
    }

    bool getRegionOfDefinition(const OfxRectI& srcRoD,
                               const OfxPointD& renderScale,
                               const CImgBlurParams& params,
                               OfxRectI* dstRoD) OVERRIDE FINAL
    {
        const OfxPointD blurSize = largestBlurSizes(params, renderScale);
        const double sx = blurSize.x;
        const double sy = blurSize.y;

        bool retval = false;

        *dstRoD = srcRoD;
        if ( _erodeBlurGaussian && params.expandRoD && !Coords::rectIsEmpty(srcRoD) ) {
            if ( !(sx > 0.) && !(sy > 0.) ) {
                return false; // identity
            }
            // the true reach of the blur (the RoI reads more: erodeBlurMargin())
            if (sx > 0.) {
                const int f = reducedBlurFactor(sx, params.erodeQuality);
                reducedBlurReach(srcRoD.x1, srcRoD.x2, f, reducedKernelRadius(eFilterGaussianFIR, sx, f), &dstRoD->x1, &dstRoD->x2);
            }
            if (sy > 0.) {
                const int f = reducedBlurFactor(sy, params.erodeQuality);
                reducedBlurReach(srcRoD.y1, srcRoD.y2, f, reducedKernelRadius(eFilterGaussianFIR, sy, f), &dstRoD->y1, &dstRoD->y2);
            }
            retval = true;
        } else if ( params.expandRoD && !Coords::rectIsEmpty(srcRoD) ) {
            if ( filterIsGaussian(params.filter) ) {
                if ( gaussianIsNoOp(params.filter, sx, params.orderX, sy, params.orderY, 1.) ) {
                    return false; // identity
                }
                if ( usesQuality(params) ) {
                    expandRoDWithQuality(srcRoD, params, sx, sy, dstRoD);
                } else {
                    cimgPadRect(*dstRoD, gaussianMargin(params, sx) + params.orderX, gaussianMargin(params, sy) + params.orderY, dstRoD);
                }
            } else if ( (params.filter == eFilterBox) || (params.filter == eFilterTriangle) || (params.filter == eFilterQuadratic) ) {
                if ( boxFamilyIsNoOp(params, sx, sy) ) {
                    return false; // identity
                }
                if ( usesQuality(params) ) {
                    expandRoDWithQuality(srcRoD, params, sx, sy, dstRoD);
                } else {
                    // versions before 5: the Box filter applied once (Box), twice (Triangle) or three times
                    const int iter = boxIterations(params.filter);
                    const int delta_pixX = iter * (int)std::ceil( (sx - 1) / 2 );
                    const int delta_pixY = iter * (int)std::ceil( (sy - 1) / 2 );
                    cimgPadRect(*dstRoD, delta_pixX + (params.orderX > 0), delta_pixY + (params.orderY > 0), dstRoD);
                }
            } else {
                assert(false);
            }

            retval = true;
        }
        if ( _edgeDetectWrapper && params.expandRoD && !Coords::rectIsEmpty(srcRoD) ) {
            // the processed channels: the pre-blur and a dilation also spread the edges
            const OfxPointI m = edgeDetectWrapperMargin(params, renderScale);
            cimgPadRect(*dstRoD, m.x, m.y, dstRoD);
            retval = true;
        }
#ifdef OFX_EXTENSIONS_NATRON
        if ( params.cropToFormat && cropRoDToFormat(srcRoD, renderScale, dstRoD) ) {
            retval = true;
        }
#endif

        return retval;
    }

#ifdef OFX_EXTENSIONS_NATRON
    // Crop To Format: clamps the output RoD to the format (at the render scale) wherever the input RoD was inside
    // the format, so that a border of the source that was outside of the format is never cropped (Crop To
    // Format is checked by default). Returns true if dstRoD changed.
    bool cropRoDToFormat(const OfxRectI& srcRoD,
                         const OfxPointD& renderScale,
                         OfxRectI* dstRoD) const
    {
        bool changed = false;
        OfxRectI srcFormat;
        _srcClip->getFormat(srcFormat);
        OfxRectI srcFormatEnclosing;
        srcFormatEnclosing.x1 = static_cast<int>( std::floor(srcFormat.x1 * renderScale.x) );
        srcFormatEnclosing.x2 = static_cast<int>( std::ceil(srcFormat.x2 * renderScale.x) );
        srcFormatEnclosing.y1 = static_cast<int>( std::floor(srcFormat.y1 * renderScale.y) );
        srcFormatEnclosing.y2 = static_cast<int>( std::ceil(srcFormat.y2 * renderScale.y) );
        srcFormat.x1 = static_cast<int>( std::ceil(srcFormat.x1 * renderScale.x) );
        srcFormat.x2 = static_cast<int>( std::floor(srcFormat.x2 * renderScale.x) );
        srcFormat.y1 = static_cast<int>( std::ceil(srcFormat.y1 * renderScale.y) );
        srcFormat.y2 = static_cast<int>( std::floor(srcFormat.y2 * renderScale.y) );
        if ( !Coords::rectIsEmpty(srcFormat) ) {
            if (dstRoD->x1 < srcFormat.x1 && srcRoD.x1 >= srcFormatEnclosing.x1) {
                dstRoD->x1 = srcFormat.x1;
                changed = true;
            }
            if (dstRoD->x2 > srcFormat.x2 && srcRoD.x2 <= srcFormatEnclosing.x2) {
                dstRoD->x2 = srcFormat.x2;
                changed = true;
            }
            if (dstRoD->y1 < srcFormat.y1 && srcRoD.y1 >= srcFormatEnclosing.y1) {
                dstRoD->y1 = srcFormat.y1;
                changed = true;
            }
            if (dstRoD->y2 > srcFormat.y2 && srcRoD.y2 <= srcFormatEnclosing.y2) {
                dstRoD->y2 = srcFormat.y2;
                changed = true;
            }
        }

        return changed;
    }
#endif

    // compute the roi required to compute rect, given params. This roi is then intersected with the image rod.
    // only called if mix != 0.
    virtual void getRoI(const OfxRectI& rect,
                        const OfxPointD& renderScale,
                        const CImgBlurParams& params,
                        OfxRectI* roi) OVERRIDE FINAL
    {
        const OfxPointD blurSize = largestBlurSizes(params, renderScale);
        const double sx = blurSize.x;
        const double sy = blurSize.y;

        if (_erodeBlurGaussian) {
            cimgPadRect(rect, erodeBlurMargin(sx, params), erodeBlurMargin(sy, params), roi);

            return;
        }
        if ( filterIsGaussian(params.filter) ) {
            if ( gaussianIsNoOp(params.filter, sx, params.orderX, sy, params.orderY, 1.) ) {
                *roi = rect;

                return;
            }

            cimgPadRect(rect, gaussianMargin(params, sx) + params.orderX, gaussianMargin(params, sy) + params.orderY, roi);
        } else if ( usesQuality(params) ) { // Box, Triangle or Quadratic with a Quality
            cimgPadRect(rect, sampledBlurMargin(sx, blurQualityFactor(params, sx), params),
                        sampledBlurMargin(sy, blurQualityFactor(params, sy), params), roi);
        } else if ( (params.filter == eFilterBox) || (params.filter == eFilterTriangle) || (params.filter == eFilterQuadratic) ) {
            const int iter = boxIterations(params.filter);
            const int delta_pixX = iter * static_cast<int>(std::floor( (sx - 1) / 2 ) + 1);
            const int delta_pixY = iter * static_cast<int>(std::floor( (sy - 1) / 2 ) + 1);
            cimgPadRect(rect, delta_pixX + (params.orderX > 0), delta_pixY + (params.orderY > 0), roi);
        } else {
            assert(false);
        }
        if (_blurPlugin == eBlurPluginEdgeDetect) {
            // EdgeDetect applies an erosion/dilation and non-maxima suppression after edge detection
            // (orderX = orderY = 1, so we did not return early above)
            const int nms = params.edgeDetectNMS ? 1 : 0;
            const int erodeX = (int)std::floor(std::abs(params.erodeSize) / params.par * renderScale.x) + nms;
            const int erodeY = (int)std::floor(std::abs(params.erodeSize) * renderScale.y) + nms;
            cimgPadRect(*roi, erodeX, erodeY, roi);
        }
        if (_edgeDetectWrapper) {
            const OfxPointI m = edgeDetectWrapperMargin(params, renderScale);
            cimgPadRect(*roi, m.x, m.y, roi);
        }
    }

    virtual void render(const RenderArguments &args,
                        const CImgBlurParams& params,
                        int x1,
                        int y1,
                        cimg_library::CImg<cimgpix_t>& /*mask*/,
                        cimg_library::CImg<cimgpix_t>& cimg,
                        int alphaChannel) OVERRIDE FINAL
    {
        //printf("blur render %g %dx%d+%d+%d (%dx%d)\n", args.time, args.renderWindow.x2-args.renderWindow.x1, args.renderWindow.y2-args.renderWindow.y1, args.renderWindow.x1, args.renderWindow.y1, cimg.width(), cimg.height());

        ofxsRenderFailsUnless(*this, params.unknownChoice == nullptr, params.unknownChoice);
        // eBlurPluginEdgeExtend only works on RGBA
        assert( !(_blurPlugin == eBlurPluginEdgeExtend && cimg.spectrum() != 4) );

        if (_blurPlugin == eBlurPluginEdgeDetect) {
            // EdgeDetect has its own render function
            return renderEdgeDetect(args, params, x1, y1, cimg, alphaChannel);
        }
       // PROCESSING.
        // This is the only place where the actual processing takes place
        const OfxPointD blurSize = blurSizes(params, args.renderScale);
        double sx = blurSize.x;
        double sy = blurSize.y;
        double sxBase = sx;
        double syBase = sy;
        if (_blurPlugin == eBlurPluginEdgeExtend) {
            // compute first size and the size ratio
            // if we smooth with kernels s, 2s, 3s, 4s, 5s … ns, where n is the number of slices
            //    the resulting variance is s^2*(1+2^2 + 3^2 + 4^2 + … + n^2) = s^2(n*(n+1)*(n+0.5)/3)
            //    the resulting sigma is thus: s * sqrt(n*(n+1)*(n+0.5)/3) = s_total
            //    so s = s_total/sqrt(n*(n+1)*(n+0.5)/3)
            //    for example, for 10 slices, s = s_total/19.62141687
            const int n = params.count;
            double sRatio = 1. / std::sqrt(n*(n+1)*(n+0.5)/3);
            sxBase = sx * sRatio; // sx is the total size (see getValuesAtTime())
            syBase = sy * sRatio;
        }
        if (_erodeBlurGaussian) {
            // ErodeBlur version 5 has its own stage (the alpha threshold is 0 for ErodeBlur)
            erodeBlurStage(args, params, x1, y1, cimg);

            return;
        }
        // ErodeBlur version 4: the remap thresholds (the other plug-ins do not remap)
        const ErodeBlurThresholds remap = (_blurPlugin == eBlurPluginErodeBlur) ?
                                          erodeThresholdsV4(params) : ErodeBlurThresholds{0., 0.};
        //std::cout << "renderScale=" << args.renderScale.x << ',' << args.renderScale.y << std::endl;
        //std::cout << "renderWindow=" << args.renderWindow.x1 << ',' << args.renderWindow.y1 << ',' << args.renderWindow.x2 << ',' << args.renderWindow.y2 << std::endl;
        //std::cout << "cimg=" << cimg.width() << ',' << cimg.height() << std::endl;
        if (_blurPlugin == eBlurPluginEdgeExtend && params.edgeExtendPremult) {
            premult(cimg);
        }
        CImg<cimgpix_t> cimg0;
        CImg<cimgpix_t> cimg1;
        if (_blurPlugin == eBlurPluginLaplacian || _blurPlugin == eBlurPluginSharpen || _blurPlugin == eBlurPluginSoften) {
            cimg0 = cimg;
        } else if (_blurPlugin == eBlurPluginChromaBlur) {
            rgbToLuminanceChromaticity(params.colorspace, cimg, cimg0);
        } else if (_blurPlugin == eBlurPluginBloom) {
            // allocate a zero-valued result image to store the sum (eBlurPluginBloom)
            cimg1.assign(cimg.width(), cimg.height(), cimg.depth(), cimg.spectrum(), 0.);
        }

        // the loop is used only for eBlurPluginBloom and eBlurPluginEdgeExtend, other filters only do one iteration
        for (int i = 0; i < params.count; ++i) {
            if ( abort() ) { return; }
            if (_blurPlugin == eBlurPluginBloom ||
                _blurPlugin == eBlurPluginEdgeExtend) {
                // copy original image (bloom) or previous image (edgeextend)
                cimg0 = cimg;
            }
            if (_blurPlugin == eBlurPluginEdgeExtend) {
                // compute blur size
                sx = sxBase * (i+1);
                sy = syBase * (i+1);
            }
            cimg_library::CImg<cimgpix_t>& cimg_blur = (_blurPlugin == eBlurPluginChromaBlur ||
                                                        _blurPlugin == eBlurPluginBloom ||
                                                        _blurPlugin == eBlurPluginEdgeExtend) ? cimg0 : cimg;
            double scale = 1.;
            if (_blurPlugin == eBlurPluginBloom) {
                scale = ipow(params.bloomRatio, i);
            }

            const BlurResult blurred = blurStage(args, params, sx, sy, scale, x1, y1, cimg_blur);
            const double derivative = derivativeScale(params, args.renderScale);
            if (derivative != 1.) {
                cimg_blur *= derivative;
            }

            if (blurred == BlurResult::eAborted) {
                return;
            }
            if (blurred == BlurResult::eSkipped) { // never for Bloom, EdgeExtend and Laplacian (blurIsSkipped)
                return;
            }

            if (_blurPlugin == eBlurPluginBloom) {
                // accumulate result
                cimg1 += cimg0;
            }
            if (_blurPlugin == eBlurPluginEdgeExtend) {
                // merge blurred image over the result
                // cimg (previous result) over cimg0 (blurred) -> cimg
                mergeOver(cimg, cimg0, cimg);
            }
        }

        if (_blurPlugin == eBlurPluginLaplacian) {
            if ( !laplacianIsIdentity(params) ) {
                cimg *= -1;
                cimg += cimg0;
            } // else cimg is the unblurred image
        } else if (_sharpenSoftenMinMax) { // Sharpen and Soften version 5
            // version 5: image + amount * (the difference between the image and its blurred version, with its
            // magnitude reduced by the Minimum and clamped to the Maximum)
            const cimgpix_t* src = cimg0.data();
            cimg_for(cimg, ptr, cimgpix_t) {
                const double a = *src++;
                *ptr = static_cast<cimgpix_t>( a + params.sharpenSoftenAmount *
                                               sharpenSoftenDelta(a - *ptr, params.sharpenSoftenMinimum, params.sharpenSoftenMaximum) );
            }
        } else if (_blurPlugin == eBlurPluginSharpen || _blurPlugin == eBlurPluginSoften) {
            cimg *= -params.sharpenSoftenAmount;
            cimg0 *= 1. + params.sharpenSoftenAmount;
            cimg += cimg0;
        } else if (_blurPlugin == eBlurPluginChromaBlur) {
            luminanceChromaticityToRgb(params.colorspace, cimg0, cimg);
        } else if (_blurPlugin == eBlurPluginBloom) {
            cimg = cimg1 / params.count;
        } else if (_blurPlugin == eBlurPluginErodeBlur) {
            erodeBlurRemap(cimg, remap.t0, remap.t1, /*stepIfCrossed=*/ false); // version 4
        }
        if ( thresholdsAlpha(params, alphaChannel != -1) ) {
            cimg_forXY(cimg, x, y) {
                float& alpha = cimg(x, y, 0, alphaChannel);
                if (alpha < params.alphaThreshold) {
                    alpha = 0.f;
                }
            }
        }
        if (_blurPlugin == eBlurPluginEdgeExtend && params.edgeExtendUnpremult) {
            unpremult(cimg);
        }
    } // render

    // true if render() zeroes the alpha values below the Alpha Threshold
    static bool thresholdsAlpha(const CImgBlurParams& params,
                                bool hasAlphaChannel)
    {
        return params.alphaThreshold > 0. && hasAlphaChannel;
    }

    // Laplacian version 5: a Size of 0 leaves the image unchanged (version 4: the image minus itself, 0)
    bool laplacianIsIdentity(const CImgBlurParams& params) const
    {
        return _laplacianSizeZeroIdentity && params.sizex == 0. && params.sizey == 0.;
    }

    virtual bool isIdentity(const IsIdentityArguments &args,
                            const CImgBlurParams& params) OVERRIDE FINAL
    {
        if (_blurPlugin == eBlurPluginLaplacian) {
            return laplacianIsIdentity(params);
        }
        if ( _blurPlugin == eBlurPluginEdgeDetect && edgeDetectMatteIsNoOp(params) ) {
            return true;
        }
        if (_blurPlugin == eBlurPluginEdgeExtend) {
            // EdgeExtend merges the image over its blurred version Slices times, even when the blur
            // does nothing (blur() is not skipped for EdgeExtend): where alpha is below 1, A over A
            // is not A, so the render is not a copy at any size (issue #337). This keeps the output
            // continuous when Size goes to 0 (on a flat area, the blur does nothing at any size).
            return false;
        }
        if (_blurPlugin == eBlurPluginErodeBlur) {
            // Version 4 remaps the values with its two thresholds and clamps them to [0,1], even when
            // the blur does nothing (issue #324). Even with erodeSize = 0 (thresholds 0 and 1), the
            // clamp changes the float images (the only depth supported) that are not in [0,1].
            // Version 5 leaves the image unchanged at size 0 (render() returns before the remap), and
            // blurs otherwise (erodeBlurGeometry()).
            return _erodeBlurGaussian && params.erodeSizeX == 0. && params.erodeSizeY == 0.;
        }
        // Sharpen and Soften: no change if the Amount is 0, or (version 5) if the Maximum is 0 (the reduced
        // difference is then 0)
        if ( (_blurPlugin == eBlurPluginSharpen || _blurPlugin == eBlurPluginSoften) &&
             ( params.sharpenSoftenAmount == 0. || (_sharpenSoftenMinMax && params.sharpenSoftenMaximum == 0.) ) ) {
            return true;
        }
        double sx, sy;
        sx = args.renderScale.x * params.sizex;
        sy = args.renderScale.y * params.sizey;

        // Blur, Bloom: the Alpha Threshold changes the alpha even when the blur does not, unless
        // render() returns before applying it, when blur() is skipped (issue #324)
        // (render() processes all the channels when there is no Process A parameter)
        // (with (Un)premult checked and ePremultRuleReference, the alpha is left unchanged: setPremultRule())
        const bool processA = ( !_processA || _processA->getValueAtTime(args.time) ) &&
                              !premultAlphaLeftOut(args.time, renderWritesAlpha(params));
        if ( thresholdsAlpha( params, renderHasAlphaChannel(_srcClip ? _srcClip->getPixelComponentCount() : 0, processA) ) &&
             !blurIsSkipped(params.filter, sx, params.orderX, sy, params.orderY, 1.) ) {
            return false;
        }

        if (_blurPlugin == eBlurPluginBloom) {
            // size of the largest blur kernel
            double scale = ipow( params.bloomRatio, (params.count - 1) );
            sx *= scale;
            sy *= scale;
        }
        bool ret = false;
        if ( filterIsGaussian(params.filter) ) {
            // Note that before commit https://github.com/dtschump/CImg/commit/2e01be63
            // the Gaussian filter still returned identity for size < 1.2 (nsigma < 0.5).
            // Now it uses  the Deriche filter, which is a good approximation.
            // Deriche works for size >= 0.24 (nsigma >= 0.1).
            ret = gaussianIsNoOp(params.filter, sx, params.orderX, sy, params.orderY, 1.);
        } else if ( (params.filter == eFilterBox) || (params.filter == eFilterTriangle) || (params.filter == eFilterQuadratic) ) {
            ret = boxFamilyIsNoOp(params, sx, sy);
        } else {
            assert(false);
        }

        return ret;
    };

    // 0: Black/Dirichlet, 1: Nearest/Neumann, 2: Repeat/Periodic
    virtual int getBoundary(const CImgBlurParams& params)  OVERRIDE FINAL { return params.boundary_i; }

    // EdgeDetect with the Alpha output writes the edge matte into alpha, even when A is not processed
    virtual bool renderWritesAlpha(const CImgBlurParams& params) const OVERRIDE FINAL { return params.edgeDetectOutputAlpha; }

    // EdgeDetect with the Alpha output does nothing if the image has no alpha channel (an RGB or XY
    // image in the filter context, where it cannot get one), or if no channel is an input (an Alpha
    // image without Process A)
    bool edgeDetectMatteIsNoOp(const CImgBlurParams& params) const
    {
        if (!params.edgeDetectOutputAlpha || !_srcClip) {
            return false;
        }
        const int nComponents = _srcClip->getPixelComponentCount();
        if ( !renderHasAlphaChannel(nComponents, /*processA=*/ true) ) {
            return true; // no alpha to write
        }
        if (nComponents == 1) {
            // the only channel is alpha: an input only if processed
            return !params.edgeDetectAlphaIsInput;
        }
        return false; // R, G, B: if none is processed, nor A, CImgFilterPluginHelper::isIdentity() says so
    }

    // EdgeDetect with the Alpha output: an RGB (or XY) input and the output are RGBA, so that the
    // matte has an alpha channel to go to. In the filter context, the plug-in cannot change the
    // Output components, which are those of Source, so it only does this in the general context,
    // as CImgFilterPluginHelperBase::getClipPreferences().
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL
    {
        CImgFilterPluginHelper<CImgBlurParams, false>::getClipPreferences(clipPreferences);
        if ( (_blurPlugin != eBlurPluginEdgeDetect) || !_edgeDetectOutput || !_srcClip || !_srcClip->isConnected() ||
             (_edgeDetectOutput->getValue() != eEdgeDetectOutputAlpha) ) {
            return;
        }
        PixelComponentEnum components = _srcClip->getPixelComponents();
        if ( (getContext() == eContextGeneral) &&
             ( (components == ePixelComponentRGB) || (components == ePixelComponentXY) ) ) {
            components = ePixelComponentRGBA;
            clipPreferences.setClipComponents(*_srcClip, components);
            clipPreferences.setClipComponents(*_dstClip, components);
        }
        // the colours are not premultiplied by the edge matte (an RGB image in the filter context, or
        // an Alpha image, gets no matte: see edgeDetectMatteIsNoOp())
        if (components == ePixelComponentRGBA) {
            clipPreferences.setOutputPremultiplication(eImageUnPreMultiplied);
        }
    }

    // describe function for plugin factories
    static void describe(ImageEffectDescriptor& desc, int majorVersion, int minorVersion, BlurPluginEnum blurPlugin = eBlurPluginBlur);

    // describeInContext function for plugin factories
    static void describeInContext(ImageEffectDescriptor& desc, ContextEnum context, int majorVersion, int minorVersion, BlurPluginEnum blurPlugin = eBlurPluginBlur);

    // the params of EdgeDetectWrapper that EdgeDetect does not have (describeInContext())
    static void describeInContextEdgeDetectWrapper(ImageEffectDescriptor& desc, PageParamDescriptor* page);

    // ErodeBlur version 5: the geometry at the render scale
    static ErodeBlurGeometry erodeGeometry(const CImgBlurParams& params,
                                           const OfxPointD& renderScale)
    {
        return erodeBlurGeometry(params.erodeSizeX * renderScale.x / params.par, params.erodeSizeY * renderScale.y);
    }

    // ErodeBlur version 4: the remap thresholds. The image is blurred with the triangle filter of width 2*|size|
    // (blurredStep()), the value of the blurred step edge at size - 0.5 is mapped to 0 and its value at size + 0.5
    // to 1, Blur moving the inner one towards the edge. (Version 5: erodeBlurStage().)
    static ErodeBlurThresholds erodeThresholdsV4(const CImgBlurParams& params)
    {
        const double s = 2 * std::abs(params.erodeSize);

        return {blurredStep( s, (params.erodeSize - 0.5) * ((params.erodeSize > 0) ? (1 - params.erodeBlur) : 1) ),
                blurredStep( s, (params.erodeSize + 0.5) * ((params.erodeSize < 0) ? (1 - params.erodeBlur) : 1) )};
    }

    // the factor of a derivative computed at the render scale: df(a*x)/dx = a*f'(a*x), once per order along each
    // axis (fixes https://github.com/NatronGitHub/Natron/issues/496); 1 without derivatives or at scale 1
    static double derivativeScale(const CImgBlurParams& params,
                                  const OfxPointD& renderScale)
    {
        if ( !( (params.orderX > 0 && renderScale.x != 1) ||
                (params.orderY > 0 && renderScale.y != 1) ) ) {
            return 1.;
        }
        double scale = 1.;
        if (params.orderX > 0) {
            scale *= renderScale.x;
            if (params.orderX > 1) {
                scale *= renderScale.x;
            }
        }
        if (params.orderY > 0) {
            scale *= renderScale.y;
            if (params.orderY > 1) {
                scale *= renderScale.y;
            }
        }

        return scale;
    }

    // a conversion of a colorspace's RGB to or from CIE XYZ (ChromaBlur), as in ofxsLut.h; the limit paths compute
    // its formula (Color::Rgb709ToXyz and the others) on MergeLimit
    using XYZConversion = void (*)(float, float, float, float*, float*, float*);
    using MergeLimit = MergeImages2D::MergeLimit;

    // ChromaBlur: separates the luminance from the chrominance, so that only the chrominance is blurred: the
    // luminance Y replaces the red channel of cimg, and the chromaticity (x, y) = (X, Y)/(X + Y + Z) (0 if X + Y +
    // Z <= 0) goes into the two channels of chroma, which is allocated. cimg has at least 3 channels. One loop,
    // instantiated per colorspace, so that the conversion is a direct (inlined) call.
    static void rgbToLuminanceChromaticity(ColorspaceEnum colorspace,
                                           CImg<cimgpix_t>& cimg,
                                           CImg<cimgpix_t>& chroma)
    {
        // ChromaBlur only supports RGB and RGBA, and components cannot be remapped
        assert(cimg.spectrum() >= 3);
        chroma.resize(cimg.width(), cimg.height(), cimg.depth(), 2);
        switch (colorspace) {
        case eColorspaceRec2020:
            return rgbToLuminanceChromaticity<&Color::rgb2020_to_xyz<float>, Color::Rgb2020ToXyz >(cimg, chroma);
        case eColorspaceACESAP0:
            return rgbToLuminanceChromaticity<&Color::rgbACESAP0_to_xyz<float>, Color::RgbACESAP0ToXyz >(cimg, chroma);
        case eColorspaceACESAP1:
            return rgbToLuminanceChromaticity<&Color::rgbACESAP1_to_xyz<float>, Color::RgbACESAP1ToXyz >(cimg, chroma);
        case eColorspaceRec709:
        default:
            return rgbToLuminanceChromaticity<&Color::rgb709_to_xyz<float>, Color::Rgb709ToXyz >(cimg, chroma);
        }
    }

    // The chromaticity of an RGB colour, none of whose channels is NaN, whose X + Y + Z is not finite (an infinite
    // channel, or a sum beyond the float range), where X / (X + Y + Z) would be inf / inf or inf - inf (NaN), or 0
    // for a sum that overflowed: the limit of the ratio, every infinite channel being the same huge value M
    // (MergeLimit), that is the ratio of the leading terms, the chromaticity of the finite colours along the same
    // ray. 0 where the limit of X + Y + Z is at most 0, as for a finite colour. Out of line, off the fast path.
    template <class ToXYZ>
    static NEVER_INLINE void chromaticityLimit(float r,
                                               float g,
                                               float b,
                                               cimgpix_t* x,
                                               cimgpix_t* y)
    {
        MergeLimit X(0.), Y(0.), Z(0.);
        ToXYZ()( &X, &Y, &Z, MergeLimit(r), MergeLimit(g), MergeLimit(b) );
        const MergeLimit sum = X + Y + Z;
        if ( !(sum.value() > 0.) ) {
            *x = 0.f;
            *y = 0.f;

            return;
        }
        const MergeLimit d = MergeLimit::leadingTerm(sum);
        *x = roundFromDouble<float>( (X / d).value() );
        *y = roundFromDouble<float>( (Y / d).value() );
    }

    template <XYZConversion toXYZ, class ToXYZLimit>
    static void rgbToLuminanceChromaticity(CImg<cimgpix_t>& cimg,
                                           CImg<cimgpix_t>& chroma)
    {
        cimgpix_t *pr = &cimg(0, 0, 0, 0);
        const cimgpix_t *pg = &cimg(0, 0, 0, 1);
        const cimgpix_t *pb = &cimg(0, 0, 0, 2);
        cimgpix_t *px = &chroma(0, 0, 0, 0), *py = &chroma(0, 0, 0, 1);
        for (std::size_t N = static_cast<std::size_t>( cimg.width() ) * cimg.height() * cimg.depth(); N; --N) {
            float X, Y, Z;
            toXYZ(*pr, *pg, *pb, &X, &Y, &Z);
            float XYZ = X + Y + Z;
            if ( UNLIKELY( !std::isfinite(XYZ) ) && !( std::isnan(*pr) || std::isnan(*pg) || std::isnan(*pb) ) ) {
                chromaticityLimit<ToXYZLimit>(*pr, *pg, *pb, px, py);
            } else {
                float invXYZ = XYZ <= 0 ? 0.f : (1.f / XYZ);
                *px = X * invXYZ;
                *py = Y * invXYZ;
            }
            *pr = Y;
            ++pr;
            ++pg;
            ++pb;
            ++px;
            ++py;
        }
    }

    // ChromaBlur: the inverse of rgbToLuminanceChromaticity(), from the luminance in the red channel of cimg and
    // the (blurred) chromaticity in chroma, back to the RGB of cimg
    static void luminanceChromaticityToRgb(ColorspaceEnum colorspace,
                                           const CImg<cimgpix_t>& chroma,
                                           CImg<cimgpix_t>& cimg)
    {
        switch (colorspace) {
        case eColorspaceRec2020:
            return luminanceChromaticityToRgb<&Color::xyz_to_rgb2020<float>, Color::XyzToRgb2020 >(chroma, cimg);
        case eColorspaceACESAP0:
            return luminanceChromaticityToRgb<&Color::xyz_to_rgbACESAP0<float>, Color::XyzToRgbACESAP0 >(chroma, cimg);
        case eColorspaceACESAP1:
            return luminanceChromaticityToRgb<&Color::xyz_to_rgbACESAP1<float>, Color::XyzToRgbACESAP1 >(chroma, cimg);
        case eColorspaceRec709:
        default:
            return luminanceChromaticityToRgb<&Color::xyz_to_rgb709<float>, Color::XyzToRgb709 >(chroma, cimg);
        }
    }

    // The RGB of chromaticity (x, y) and luminance Y where Y / y is not finite (an infinite luminance, or a quotient
    // beyond the float range), where x Y / y and (1 - x - y) Y / y would be the same infinity (or NaN for a zero
    // factor), which loses the ratio X:Y:Z: X = (x / y) Y and Z = ((1 - x - y) / y) Y, an infinite Y being a huge
    // value M (MergeLimit), so that the colour is the limit along the ray of the chromaticity. Out of line, off the
    // fast path.
    template <class FromXYZ>
    static NEVER_INLINE void rgbLimit(float x,
                                      float y,
                                      float Y,
                                      cimgpix_t* r,
                                      cimgpix_t* g,
                                      cimgpix_t* b)
    {
        const MergeLimit lY(Y);
        const MergeLimit X = MergeLimit( (double)x / y ) * lY;
        const MergeLimit Z = MergeLimit( (1. - x - y) / y ) * lY;
        MergeLimit lr(0.), lg(0.), lb(0.);
        FromXYZ()(&lr, &lg, &lb, X, lY, Z);
        *r = roundFromDouble<float>( lr.value() );
        *g = roundFromDouble<float>( lg.value() );
        *b = roundFromDouble<float>( lb.value() );
    }

    template <XYZConversion fromXYZ, class FromXYZLimit>
    static void luminanceChromaticityToRgb(const CImg<cimgpix_t>& chroma,
                                           CImg<cimgpix_t>& cimg)
    {
        cimgpix_t *pr = &cimg(0, 0, 0, 0);
        cimgpix_t *pg = &cimg(0, 0, 0, 1);
        cimgpix_t *pb = &cimg(0, 0, 0, 2);
        const cimgpix_t *px = &chroma(0, 0, 0, 0);
        const cimgpix_t *py = &chroma(0, 0, 0, 1);
        for (std::size_t N = static_cast<std::size_t>( cimg.width() ) * cimg.height() * cimg.depth(); N; --N) {
            float Y = *pr;
            // y is zero where the chrominance is zero (e.g. black areas): avoid NaN
            const float Yy = (*py != 0.f) ? (Y / *py) : 0.f;
            if ( UNLIKELY( std::isinf(Yy) ) && !std::isnan(*px) ) {
                rgbLimit<FromXYZLimit>(*px, *py, Y, pr, pg, pb);
            } else {
                float X, Z;
                xyYToXYZ(*px, *py, Yy, &X, &Z);
                float r, g, b;
                fromXYZ(X, Y, Z, &r, &g, &b);
                *pr = r;
                *pg = g;
                *pb = b;
            }
            ++pr;
            ++pg;
            ++pb;
            ++px;
            ++py;
        }
    }

    // Blur version 5: true if the blur is done by reducedBlur(), with the Quality: the FIR Gaussian, and the
    // Box, Triangle and Quadratic filters sampled at the pixels (even when the factor is 1), without
    // derivatives
    static bool usesQuality(const CImgBlurParams& params)
    {
        const bool filter = (params.filter == eFilterGaussianFIR) || (params.filter == eFilterBox) ||
                            (params.filter == eFilterTriangle) || (params.filter == eFilterQuadratic);

        return params.quality >= 0 && filter && params.orderX == 0 && params.orderY == 0;
    }

    // Blur version 5: the reduction factor of the axis of size s (1 without the Quality)
    static int blurQualityFactor(const CImgBlurParams& params,
                                 double s)
    {
        return usesQuality(params) ? reducedBlurFactor(s, params.quality) : 1;
    }

    // Blur version 5: the pixels that the blur on an image reduced by f (see Quality) reads or writes beyond
    // those of the FIR Gaussian of the same size (up to two reduced pixels)
    static int reducedBlurMargin(int f)
    {
        return (f > 1) ? 2 * f + 1 : 0;
    }

    // Blur version 5: the margin, in pixels, that the Box, Triangle or Quadratic blur of size s on an image
    // reduced by f reads around a pixel (its RoI; it spreads it less, see reducedBlurReach()): the radius of the sampled kernel of
    // size s/f, in reduced pixels, plus the two reduced pixels of the reduction and of the enlargement
    static int sampledBlurMargin(double s,
                                 int f,
                                 const CImgBlurParams& params)
    {
        if ( sampledFilterIsNoOp(params.filter, s) ) { // the identity (also for NaN)
            return 0;
        }
        const double margin = static_cast<double>(f) * ( sampledKernelRadius(params.filter, s / f) + 2 ) + 1.;

        // clamped, so that an absurd size cannot overflow the int conversion
        return static_cast<int>( (std::min)(margin, static_cast<double>(kFirGaussianMaxRadius)) );
    }

    // ErodeBlur version 5: the margin, in pixels, that the blur of size s with the Quality of params reads
    // around a pixel (the reduced blur reads up to two reduced pixels more)
    static int erodeBlurMargin(double s,
                               const CImgBlurParams& params)
    {
        if ( !(s > 0.) ) {
            return 0;
        }
        const int f = reducedBlurFactor(s, params.erodeQuality);
        const double margin = (std::max)( 3., std::ceil(s * 1.5) ) + reducedBlurMargin(f);

        // clamped, so that an absurd size cannot overflow the int conversion
        return static_cast<int>( (std::min)(margin, static_cast<double>(kFirGaussianMaxRadius)) );
    }

    // the blur sizes in pixels at the render scale: those of the FIR Gaussian for ErodeBlur version 5
    // (erodeBlurGeometry()), else the scaled sizes
    OfxPointD blurSizes(const CImgBlurParams& params,
                        const OfxPointD& renderScale) const
    {
        if (_erodeBlurGaussian) {
            const ErodeBlurGeometry g = erodeGeometry(params, renderScale);

            return {g.sx, g.sy};
        }

        return {renderScale.x * params.sizex, renderScale.y * params.sizey};
    }

    // the sizes of the largest blur that render() applies (blurSizes()): Bloom's last one, the base sizes times
    // bloomRatio^(count - 1); for EdgeExtend, the largest one is the total size, the first one
    OfxPointD largestBlurSizes(const CImgBlurParams& params,
                               const OfxPointD& renderScale) const
    {
        OfxPointD s = blurSizes(params, renderScale);
        if (_blurPlugin == eBlurPluginBloom) {
            const double scale = ipow( params.bloomRatio, (params.count - 1) );
            s.x *= scale;
            s.y *= scale;
        }

        return s;
    }

    // the margin, in pixels, that a (quasi-)Gaussian blur of size s reads around a pixel (and spreads it, for
    // Expand RoD without the Quality: reducedBlurReach() with it): 1.5 times the size (the FIR Gaussian's crop, at least 3 pixels for the IIR ones), plus the
    // two reduced pixels of the Quality's reduction and enlargement (Blur version 5)
    static int gaussianMargin(const CImgBlurParams& params,
                              double s)
    {
        return (std::max)( 3, (int)std::ceil(s * 1.5) ) + reducedBlurMargin( blurQualityFactor(params, s) );
    }

    // true if the Box, Triangle or Quadratic filter of sizes sx and sy (pixels) is the identity: in Blur
    // version 5 (usesQuality()), the sampled filters (sampledFilterIsNoOp()); otherwise (the versions before 5,
    // and the derivatives), a size of at most 1 and no derivative
    static bool boxFamilyIsNoOp(const CImgBlurParams& params,
                                double sx,
                                double sy)
    {
        if ( usesQuality(params) ) {
            return sampledFilterIsNoOp(params.filter, sx) && sampledFilterIsNoOp(params.filter, sy);
        }

        return sx <= 1 && sy <= 1 && params.orderX == 0 && params.orderY == 0;
    }

    // versions before 5 of the Box, Triangle and Quadratic filters: the number of times the Box filter is applied
    static int boxIterations(FilterEnum filter)
    {
        return (filter == eFilterBox) ? 1 : ( (filter == eFilterTriangle) ? 2 : 3 );
    }

    // true if blur() does not modify the image and returns BlurResult::eSkipped: a (quasi-)Gaussian blur with a
    // tiny sigma, except for Bloom, EdgeExtend and Laplacian (render() then returns early, except for
    // these). Used by blur() and isIdentity().
    bool blurIsSkipped(FilterEnum filter,
                       double sx, int orderX,
                       double sy, int orderY,
                       double scale) const
    {
        return (_blurPlugin != eBlurPluginBloom) && (_blurPlugin != eBlurPluginEdgeExtend) && (_blurPlugin != eBlurPluginLaplacian) &&
               gaussianIsNoOp(filter, sx, orderX, sy, orderY, scale);
    }

    // true for a (quasi-)Gaussian filter with a sigma too small to blur (and no derivative). Used by
    // blurIsSkipped() and isIdentity().
    static bool gaussianIsNoOp(FilterEnum filter,
                               double sx, int orderX,
                               double sy, int orderY,
                               double scale)
    {
        if ( !filterIsGaussian(filter) ) {
            return false;
        }
        if (filter == eFilterGaussianFIR) {
            return firGaussianRadius(sx * scale) == 0 && firGaussianRadius(sy * scale) == 0 && orderX == 0 && orderY == 0;
        }
        const float sigmax = static_cast<float>(sx * scale / 2.4);
        const float sigmay = static_cast<float>(sy * scale / 2.4);

        return (sigmax < 0.1) && (sigmay < 0.1) && (orderX == 0) && (orderY == 0);
    }

    // what blur() did
    enum class BlurResult
    {
        eBlurred, // the image was filtered
        eSkipped, // the filter does nothing at this size: the image is unchanged
        eAborted, // the render was aborted: the image may be partly filtered
    };

    // ErodeBlur version 5, Blur version 5: the blur of sizes sx and sy (in pixels) on the image reduced by fx
    // and fy (reducedBlurAxis()): the FIR Gaussian, or the Box, Triangle or Quadratic filter (Blur); x1, y1 is the
    // pixel position of the image origin. The region read (outside it, the nearest pixel is repeated, or black) is
    // the source RoD, or with imageRegion the whole image (an image computed from the source, which may extend
    // beyond its RoD: EdgeDetectWrapper's edges)
    BlurResult reducedBlur(const RenderArguments &args,
                         int fx,
                         int fy,
                         bool neumann,
                         double sx,
                         double sy,
                         int x1,
                         int y1,
                         cimg_library::CImg<cimgpix_t>& img,
                         FilterEnum filter = eFilterGaussianFIR,
                         bool imageRegion = false)
    {
        if ( !(sx > 0.) && !(sy > 0.) ) {
            return BlurResult::eSkipped; // size 0
        }
        OfxRectI rod = {x1, y1, x1 + img.width(), y1 + img.height()};
        if ( !imageRegion && _srcClip && _srcClip->isConnected() ) {
            Coords::toPixelEnclosing(_srcClip->getRegionOfDefinition(args.time), args.renderScale, _srcClip->getPixelAspectRatio(), &rod);
        }
        auto aborted = [this]() { return abort(); };
        const bool done = reducedBlurAxis(img, sx, fx, Axis::eX, x1, rod.x1, rod.x2, neumann, aborted, filter) &&
                          reducedBlurAxis(img, sy, fy, Axis::eY, y1, rod.y1, rod.y2, neumann, aborted, filter);

        return done ? BlurResult::eBlurred : BlurResult::eAborted;
    }

    // The blur of sizes sx and sy (pixels, times scale) with the filter, followed by orderX and orderY
    // derivatives, at full resolution; boundary: the nearest pixel is repeated outside the image (else black).
    // One function per filter family: blurFirGaussian(), blurRecursiveGaussian() and blurIteratedBox().
    BlurResult blur(FilterEnum filter,
                    double sx, int orderX,
                    double sy, int orderY,
                    double scale, bool boundary,
                    cimg_library::CImg<cimgpix_t>& cimg_blur)
    {
        if ( blurIsSkipped(filter, sx, orderX, sy, orderY, scale) ) {
            return BlurResult::eSkipped;
        }
        switch (filter) {
        case eFilterGaussianFIR:
            return blurFirGaussian(sx * scale, orderX, sy * scale, orderY, boundary, cimg_blur);
        case eFilterQuasiGaussian:
        case eFilterGaussian:
            return blurRecursiveGaussian(filter, sx * scale, orderX, sy * scale, orderY, boundary, cimg_blur);
        case eFilterBox:
        case eFilterTriangle:
        case eFilterQuadratic:
            return blurIteratedBox(filter, sx, orderX, sy, orderY, scale, boundary, cimg_blur);
        }
        // not a FilterEnum value (the filter comes from a choice parameter): leave the image unchanged
        assert(false);

        return BlurResult::eSkipped;
    }

    // the FIR Gaussian (firGaussian()) of sizes sx and sy, with its derivatives
    BlurResult blurFirGaussian(double sx, int orderX,
                               double sy, int orderY,
                               bool boundary,
                               cimg_library::CImg<cimgpix_t>& cimg_blur)
    {
        auto aborted = [this]() { return abort(); };
        const bool done = firGaussian(cimg_blur, sx, orderX, Axis::eX, boundary, aborted) &&
                          firGaussian(cimg_blur, sy, orderY, Axis::eY, boundary, aborted);

        return done ? BlurResult::eBlurred : BlurResult::eAborted;
    }

    // the recursive (IIR) filters of CImg, of standard deviation size/2.4: the Gaussian (Young-van Vliet) or the
    // quasi-Gaussian (Deriche), with their derivatives
    BlurResult blurRecursiveGaussian(FilterEnum filter,
                                     double sx, int orderX,
                                     double sy, int orderY,
                                     bool boundary,
                                     cimg_library::CImg<cimgpix_t>& cimg_blur)
    {
        float sigmax = (float)(sx / 2.4);
        float sigmay = (float)(sy / 2.4);
        // VanVliet filter was inexistent before 1.53, and buggy before CImg.h from
        // 57ffb8393314e5102c00e5f9f8fa3dcace179608 Thu Dec 11 10:57:13 2014 +0100
        if (filter == eFilterGaussian) {
#         ifdef cimgblur_internal_vanvliet
            vanvliet(cimg_blur, /*cimg_blur.vanvliet(*/ sigmax, orderX, 'x', boundary);
            vanvliet(cimg_blur, /*cimg_blur.vanvliet(*/ sigmay, orderY, 'y', boundary);
#         else
            cimg_blur.vanvliet(sigmax, orderX, 'x', boundary);
            if ( abort() ) { return BlurResult::eAborted; }
            cimg_blur.vanvliet(sigmay, orderY, 'y', boundary);
#         endif
        } else {
            cimg_blur.deriche(sigmax, orderX, 'x', boundary);
            if ( abort() ) { return BlurResult::eAborted; }
            cimg_blur.deriche(sigmay, orderY, 'y', boundary);
        }

        return BlurResult::eBlurred;
    }

    // the Box, Triangle and Quadratic filters before version 5 (or with derivatives): CImg's box filter of width
    // size*scale, applied boxIterations() times, with its derivatives
    BlurResult blurIteratedBox(FilterEnum filter,
                               double sx, int orderX,
                               double sy, int orderY,
                               double scale, bool boundary,
                               cimg_library::CImg<cimgpix_t>& cimg_blur)
    {
        const int iter = boxIterations(filter);
        // CImg::boxfilter has the following check:
        // if (is_empty() || !boxsize || (boxsize<=1 && !order)) return *this;
        // but we still want size <= 0 to compute derivatives.
        if (orderX && sx <= 0.) {
            sx = 1e-8 / scale; // make sure sx*scale << 1
        }
        if (orderY && sy <= 0.) {
            sy = 1e-8 / scale; // make sure sx*scale << 1
        }

#     ifdef cimgblur_internal_boxfilter
        boxfilter(cimg_blur, /*cimg_blur.boxfilter(*/ static_cast<float>(sx * scale), orderX, 'x', boundary, iter);
        if ( abort() ) { return BlurResult::eAborted; }
        boxfilter(cimg_blur, /*cimg_blur.boxfilter(*/ static_cast<float>(sy * scale), orderY, 'y', boundary, iter);
#     else
        cimg_blur.boxfilter(static_cast<float>(sx * scale), orderX, 'x', boundary, iter);
        if ( abort() ) { return BlurResult::eAborted; }
        cimg_blur.boxfilter(static_cast<float>(sy * scale), orderY, 'y', boundary, iter);
#     endif

        return BlurResult::eBlurred;
    }

    // The blur of render() (one pass of the loop: scale is Bloom's kernel scale, 1 for the other plug-ins), of
    // sizes sx and sy in pixels at the render scale: with the Quality (Blur version 5: usesQuality()), on the
    // reduced image (reducedBlur()), else at full resolution (blur()). ErodeBlur version 5 uses
    // erodeBlurStage(). x1, y1 is the pixel position of the image origin.
    BlurResult blurStage(const RenderArguments &args,
                         const CImgBlurParams& params,
                         double sx,
                         double sy,
                         double scale,
                         int x1,
                         int y1,
                         cimg_library::CImg<cimgpix_t>& img)
    {
        // with the Quality, the Periodic boundary (not offered) is Nearest, as in the other paths that take
        // boundary_i as a bool
        // (size 0 goes through blur(), which keeps the Box, Triangle and Quadratic identity a render)
        const bool reduced = usesQuality(params) && (sx > 0. || sy > 0.) &&
                             !blurIsSkipped(params.filter, sx, params.orderX, sy, params.orderY, scale);
        if (reduced) {
            return reducedBlur(args, blurQualityFactor(params, sx * scale), blurQualityFactor(params, sy * scale),
                               (bool)params.boundary_i, sx * scale, sy * scale, x1, y1, img, params.filter);
        }

        return blur(params.filter, sx, params.orderX, sy, params.orderY, scale, (bool)params.boundary_i, img);
    }

    // ErodeBlur version 5: the erosion (or dilation) of img by the signed sizes params.erodeSizeX and
    // erodeSizeY (canonical, erodeGeometry()) with params.erodeBlur and params.erodeQuality: the FIR Gaussian
    // blur of erodeBlurGeometry() on the image reduced as the Quality says, the nearest pixel repeated outside
    // the image (the source RoD, or with imageRegion the edges of img: reducedBlur()), then the remap of
    // erodeBlurThresholds(), clamped to [0,1]. Sizes 0, 0 leave img unchanged (BlurResult::eSkipped). x1, y1 is
    // the pixel position of the image origin.
    BlurResult erodeBlurStage(const RenderArguments &args,
                              const CImgBlurParams& params,
                              int x1,
                              int y1,
                              cimg_library::CImg<cimgpix_t>& img,
                              bool imageRegion = false)
    {
        const ErodeBlurGeometry g = erodeGeometry(params, args.renderScale);
        const BlurResult blurred = reducedBlur(args, reducedBlurFactor(g.sx, params.erodeQuality),
                                               reducedBlurFactor(g.sy, params.erodeQuality),
                                               /*neumann=*/ true, g.sx, g.sy, x1, y1, img, eFilterGaussianFIR,
                                               imageRegion);
        if (blurred != BlurResult::eBlurred) {
            return blurred;
        }
        const ErodeBlurThresholds remap = erodeBlurThresholds(g.radius(), params.erodeBlur, g.erode);
        erodeBlurRemap(img, remap.t0, remap.t1, /*stepIfCrossed=*/ true);

        return BlurResult::eBlurred;
    }

    // EdgeDetect: alphaChannel is the alpha channel of cimg, or -1; x1, y1 is the pixel position of its origin
    void renderEdgeDetect(const RenderArguments &args,
                          const CImgBlurParams& params,
                          int x1,
                          int y1,
                          cimg_library::CImg<cimgpix_t>& cimg,
                          int alphaChannel)
    {
        if (!params.edgeDetectOutputAlpha) {
            edgeDetectStages(args, params, x1, y1, cimg, EdgeDetectResult::eChannels);

            return;
        }
        if (alphaChannel < 0) {
            // no alpha channel to write (an RGB image in the filter context): unchanged, an identity
            // (edgeDetectMatteIsNoOp())
            return;
        }
        // the alpha channel is the last one, after the processed R, G and B; it is an input only if
        // it is processed
        assert( alphaChannel == cimg.spectrum() - 1 );
        const int nInputs = params.edgeDetectAlphaIsInput ? cimg.spectrum() : alphaChannel;
        if (nInputs == 0) {
            // no channel is processed (an Alpha image without Process A): unchanged, an identity
            // (edgeDetectMatteIsNoOp())
            return;
        }
        CImg<cimgpix_t> matte = cimg.get_channels(0, nInputs - 1);
        edgeDetectStages(args, params, x1, y1, matte, EdgeDetectResult::eMatte);
        if ( abort() ) { return; }
        assert(matte.spectrum() == 1 && matte.width() == cimg.width() && matte.height() == cimg.height());
        cimg_forXY(matte, x, y) {
            cimg(x, y, 0, alphaChannel) = matte(x, y);
        }
    }

    // The gradient (gx, gy), flipped so that its largest component is positive: the sum of such
    // gradients estimates the gradient direction of a multi-channel image (for the non-maxima
    // suppression).
    static std::pair<double, double> alignGradientSign(double gx,
                                                       double gy)
    {
        if ( (std::abs(gx) > std::abs(gy)) ? (gx < 0) : (gy < 0) ) {
            return std::make_pair(-gx, -gy);
        }

        return std::make_pair(gx, gy);
    }

    // The sum over the channels of the gradients at (x, y), each flipped by alignGradientSign() if
    // align is true (versions < 5 of the RMS operation do not flip them).
    static std::pair<double, double> gradientSum(const CImgList<cimgpix_t>& grad,
                                                 int x,
                                                 int y,
                                                 bool align)
    {
        double gradx = 0.;
        double grady = 0.;
        cimg_forC(grad[0], c) {
            std::pair<double, double> g(grad[0](x, y, 0, c), grad[1](x, y, 0, c));
            if (align) {
                g = alignGradientSign(g.first, g.second);
            }
            gradx += g.first;
            grady += g.second;
        }

        return std::make_pair(gradx, grady);
    }

    // What detectEdges() leaves in its image
    enum class EdgeDetectResult
    {
        eChannels, // the edges of each channel (Separate), or the combined edges in every channel
        eMatte, // one channel: the combined edges (the sum of the per-channel magnitudes in Separate mode)
    };

    // The edges of img, in place (see detectEdges()). EdgeDetectWrapper: Blur 5's blur before (blurStage(), with
    // preBlurParams()), and ErodeBlur 5's erosion after (erodeBlurStage()), so that the threshold of
    // detectEdges() comes before the erosion. x1, y1 is the pixel position of the image origin.
    void edgeDetectStages(const RenderArguments &args,
                          const CImgBlurParams& params,
                          int x1,
                          int y1,
                          cimg_library::CImg<cimgpix_t>& img,
                          EdgeDetectResult result)
    {
        if (params.preBlurX > 0. || params.preBlurY > 0.) {
            assert(_edgeDetectWrapper);
            const CImgBlurParams b = preBlurParams(params);
            if (blurStage(args, b, args.renderScale.x * b.sizex, args.renderScale.y * b.sizey, 1., x1, y1, img) ==
                BlurResult::eAborted) {
                return;
            }
        }
        detectEdges(args, params, img, result);
        if ( _edgeDetectWrapper && !abort() ) {
            // the edges may extend beyond the source RoD (Expand RoD): with a reduction, the erosion repeats
            // their own last pixels, as it does without one (firGaussian()); erodeSize 0: unchanged
            erodeBlurStage(args, params, x1, y1, img, /*imageRegion=*/ true);
        }
    }

    // The edges of cimg, in place. With EdgeDetectResult::eMatte, cimg must not be shared: it is
    // replaced by a single channel.
    void detectEdges(const RenderArguments &args,
                     const CImgBlurParams& params,
                     cimg_library::CImg<cimgpix_t>& cimg,
                     EdgeDetectResult result)
    {
        // PROCESSING.
        // This is the only place where the actual processing takes place
        double sx = args.renderScale.x * params.sizex;
        double sy = args.renderScale.y * params.sizey;
        //std::cout << "renderScale=" << args.renderScale.x << ',' << args.renderScale.y << std::endl;
        //std::cout << "renderWindow=" << args.renderWindow.x1 << ',' << args.renderWindow.y1 << ',' << args.renderWindow.x2 << ',' << args.renderWindow.y2 << std::endl;
        //std::cout << "cimg=" << cimg.width() << ',' << cimg.height() << std::endl;
        CImgList<cimgpix_t> grad;


        if ( edgeDetectFilterIs3x3(params.edgeDetectFilter) ) {
            // blur cimg, then compute gradients
            if (blur(params.filter, // should be box
                     sx, 0,
                     sy, 0,
                     1., (bool)params.boundary_i,
                     cimg) == BlurResult::eAborted) {
                return;
            }
            grad = gradient3x3(cimg, params.edgeDetectFilter, params.edgeDetectNormalize);
        } else {
            // compute gradients
            grad.assign(cimg, cimg);
            // a skipped blur leaves the image unchanged (it never happens with a derivative)
            if (blur(params.filter,
                     sx, 1,
                     sy, 0,
                     1., (bool)params.boundary_i,
                     grad[0]) == BlurResult::eAborted ||
                blur(params.filter,
                     sx, 0,
                     sy, 1,
                     1., (bool)params.boundary_i,
                     grad[1]) == BlurResult::eAborted) {
                return;
            }
        }

        if ( abort() ) { return; }

        // if blur > 0 normalize the gradients so that the response of a vertical step-edge is exactly 1
        // for Gaussian and quasi-gaussian:
        // if blurred, multiply by 2 * pi * sigma^2, with sigma = (sx * scale / 2.4)
        // > int(x*exp(-x^2/(2*sigma^2))/(2*pi*sigma^4), x = 0 .. infinity);
        //
        // for Box, Triangle, and quadratic, derivatives are obtained using centered finite differences:
        // (I(1) - I(-1))/2
        // It can easily be shouwn that the derivative at 0 is the integral from 0 to 1 of the impulse response.
        //
        // for Box: if blurred, multiply by size
        // > simplify(int(1/s, x = 0 .. 1));
        //
        // for Triangle: if blurred, multiply by (2*s^2)/ (2*s+1) =
        // > simplify(int(1/s+x/(s*s), x = 0 .. 1));
        //
        // for Quadratic, multiply by (12*s^3)/(9*s^2-4)
        // > simplify(int((-4*(x-1)^2+3*s^2)/(4*s^3), x = 0 .. 1));
        switch (params.filter) {
            case eFilterBox:
                if (sx > 1.) {
                    grad[0] *= sx;
                }
                if (sy > 1.) {
                    grad[1] *= sy;
                }
                break;
            case eFilterTriangle:
                if (sx > 1.) {
                    grad[0] *= 2*sx*sx / (2*sx+1);
                }
                if (sy > 1.) {
                    grad[1] *= 2*sy*sy / (2*sy+1);
                }
               break;
            case eFilterQuadratic:
                if (sx > 1.) {
                    grad[0] *= (12*sx*sx*sx)/(9*sx*sx-4);
                }
                if (sy > 1.) {
                    grad[1] *= (12*sy*sy*sy)/(9*sy*sy-4);
                }
                break;
            case eFilterGaussian:
            case eFilterQuasiGaussian:
            case eFilterGaussianFIR: // not an EdgeDetect filter
                if (sx / 2.4 >= 0.1) {
                    grad[0] *= 2. * OFXS_PI * (sx/2.4) * (1. /* should be sx */ /2.4);
                }
                if (sy / 2.4 >= 0.1) {
                    grad[1] *= 2. * OFXS_PI * (sy/2.4) * (1. /* should be sy */ /2.4);
                }
                break;
        }

        bool separate = (params.edgeDetectMultiChannel == eEdgeDetectMultiChannelSeparate) ||
                        (cimg.spectrum() == 1 && params.edgeDetectMultiChannel != eEdgeDetectMultiChannelSum);
        if (separate) {
            cimg_forXYC(cimg, x, y, c) {
                double gx = grad[0](x, y, 0, c);
                double gy = grad[1](x, y, 0, c);
                // gradient direction is unchanged
                double sqe = gx * gx + gy * gy;
                double e = std::sqrt( (std::max)(sqe, 0.) );
                cimg(x, y, 0, c) = static_cast<T>(e);
            }
        } else if (params.edgeDetectMultiChannel == eEdgeDetectMultiChannelRMS) {
            cimg_forXY(cimg, x, y) {
                double sumsq = 0;
                cimg_forC(cimg, c) {
                    double gx = grad[0](x, y, 0, c);
                    double gy = grad[1](x, y, 0, c);
                    sumsq += gx * gx + gy * gy;
                }
                // estimate gradient direction by making the largest component positive and summing
                // (versions < 5 tested std::abs(g) < 0, which is always false)
                const std::pair<double, double> g = gradientSum(grad, x, y, _edgeDetectRMSSignFix);
                const double gradx = g.first;
                const double grady = g.second;
                double sqe = sumsq / cimg.spectrum();
                double e = std::sqrt( (std::max)(sqe, 0.) );
                cimg_forC(cimg, c) {
                    cimg(x, y, 0, c) = static_cast<T>(e);
                    grad[0](x, y, 0, c) = static_cast<T>(gradx);
                    grad[1](x, y, 0, c) = static_cast<T>(grady);
                }
            }
        } else if (params.edgeDetectMultiChannel == eEdgeDetectMultiChannelMax) {
            cimg_forXY(cimg, x, y) {
                double maxsq = 0;
                double gradx = 0.;
                double grady = 0.;
                cimg_forC(cimg, c) {
                    double gx = grad[0](x, y, 0, c);
                    double gy = grad[1](x, y, 0, c);
                    double sq = gx * gx + gy * gy;
                    if (sq > maxsq) {
                        maxsq = sq;
                        gradx = gx;
                        grady = gy;
                    }
                }
                double e = std::sqrt( (std::max)(maxsq, 0.) );
                cimg_forC(cimg, c) {
                    cimg(x, y, 0, c) = static_cast<T>(e);
                    grad[0](x, y, 0, c) = static_cast<T>(gradx);
                    grad[1](x, y, 0, c) = static_cast<T>(grady);
                }
            }
        } else if (params.edgeDetectMultiChannel == eEdgeDetectMultiChannelTensor) {
            /*
             Di Zenzo edge magnitude:

             Jx = rx.^2 + gx.^2 + bx.^2;
             Jy = ry.^2 + gy.^2 + by.^2;
             Jxy = rx.*ry + gx.*gy + bx.*by;

             %compute first (greatest) eigenvalue of 2x2 matrix J'*J.
             %note that the abs() is only needed because some values may be slightly
             %negative due to round-off error.
             %See Section 1.3 of The Matrix Cookbook (available online).
             D = sqrt(abs(Jx.^2 - 2*Jx.*Jy + Jy.^2 + 4*Jxy.^2));
             e1 = (Jx + Jy + D) / 2;
             %the 2nd eigenvalue would be:  e2 = (Jx + Jy - D) / 2;
             
             edge_magnitude = sqrt(e1);
             
             %eigenvector corresponding to this eigenvalue: (Jxy, e1 - Jx)

             */
            cimg_forXY(cimg, x, y) {
                double Jx = 0.;
                double Jy = 0.;
                double Jxy = 0.;
                cimg_forC(cimg, c) {
                    double gx = grad[0](x, y, 0, c);
                    double gy = grad[1](x, y, 0, c);
                    Jx += gx * gx;
                    Jy += gy * gy;
                    Jxy += gx * gy;
                }
                double sqD = Jx * Jx - 2 * Jx * Jy + Jy * Jy + 4 * Jxy * Jxy;
                double D = std::sqrt( (std::max)(sqD, 0.) );
                double e1 = (Jx + Jy + D) / 2;
                double dirx = Jxy;
                double diry = e1 - Jx;
                if ( ( std::isinf(Jx) || std::isinf(Jy) ) && !std::isnan(Jx + Jy) ) {
                    // an infinite gradient (and none NaN): e1, at least max(Jx, Jy), is infinite, where sqD is
                    // inf - inf and Jxy may be inf times 0, both NaN (#753); the eigenvector is along the
                    // infinite axis if only one is (else unknown: NaN, which the non-maxima suppression drops)
                    e1 = std::numeric_limits<double>::infinity();
                    if ( !std::isinf(Jy) ) {
                        dirx = 1.;
                        diry = 0.;
                    } else if ( !std::isinf(Jx) ) {
                        dirx = 0.;
                        diry = 1.;
                    }
                }
                double e = std::sqrt( (std::max)(e1, 0.) );
                cimg_forC(cimg, c) {
                    cimg(x, y, 0, c) = static_cast<T>(e);
                    grad[0](x, y, 0, c) = static_cast<T>(dirx);
                    grad[1](x, y, 0, c) = static_cast<T>(diry);
                }
            }
        } else if (params.edgeDetectMultiChannel == eEdgeDetectMultiChannelSum) {
            cimg_forXY(cimg, x, y) {
                double sum = 0.;
                cimg_forC(cimg, c) {
                    sum += std::abs( (double)grad[0](x, y, 0, c) ) + std::abs( (double)grad[1](x, y, 0, c) );
                }
                const std::pair<double, double> g = gradientSum(grad, x, y, /*align=*/ true);
                cimg_forC(cimg, c) {
                    cimg(x, y, 0, c) = static_cast<T>(sum);
                    grad[0](x, y, 0, c) = static_cast<T>(g.first);
                    grad[1](x, y, 0, c) = static_cast<T>(g.second);
                }
            }
        }

        if ( abort() ) { return; }

        if ( (result == EdgeDetectResult::eMatte) && (cimg.spectrum() > 1) ) {
            // one channel: in Separate mode, the sum of the per-channel magnitudes (the gradient
            // direction is estimated as in RMS mode); in the other modes, all channels are the same
            if (separate) {
                cimg_forXY(cimg, x, y) {
                    double sum = 0.;
                    cimg_forC(cimg, c) {
                        sum += cimg(x, y, 0, c);
                    }
                    const std::pair<double, double> g = gradientSum(grad, x, y, /*align=*/ true);
                    cimg(x, y, 0, 0) = static_cast<T>(sum);
                    grad[0](x, y, 0, 0) = static_cast<T>(g.first);
                    grad[1](x, y, 0, 0) = static_cast<T>(g.second);
                }
                separate = false;
            }
            cimg.channel(0);
            grad[0].channel(0);
            grad[1].channel(0);
        }

        if ( abort() ) { return; }

        // the Erode size: a NaN in the structuring element gives NaN, whatever the render window (CImgMorpho.h)
        if ( params.erodeSize > 0 ) {
            cimgMorpho(cimg, /*erode=*/ true,
                       (int)std::floor((std::max)(0., params.erodeSize / params.par) * args.renderScale.x),
                       (int)std::floor((std::max)(0., params.erodeSize) * args.renderScale.y) );
        }
        if ( abort() ) { return; }

        if ( params.erodeSize < 0 ) {
            cimgMorpho(cimg, /*erode=*/ false,
                       (int)std::floor((std::max)(0., -params.erodeSize / params.par) * args.renderScale.x),
                       (int)std::floor((std::max)(0., -params.erodeSize) * args.renderScale.y) );
        }
        if (params.edgeDetectNMS) {
            nms(cimg, grad[0], grad[1], separate);
        }
        if (params.edgeDetectThreshold > 0.) {
            const T threshold = static_cast<T>(params.edgeDetectThreshold);
            cimg_for(cimg, p, T) {
                if (*p < threshold) {
                    *p = 0; // NaN is left as is
                }
            }
        }
    }

    // The limit of w1 (a1 - b1) + w0 ((a0 - b0) + (a2 - b2)) (without the w0 terms if w0 is 0) when every infinite
    // value is a value of its sign whose magnitude V goes to infinity, the same V for all: the infinite values give
    // +-inf if their weights do not cancel, else the finite values give the result. So an infinite plateau is flat
    // (inf - inf is 0, as V - V is), and the infinities on either side of a pixel cancel as equal values would,
    // where the plain sum is NaN (#753). A NaN value gives NaN.
    static double gradient3x3Limit(double w1,
                                   double a1,
                                   double b1,
                                   double w0,
                                   double a0,
                                   double b0,
                                   double a2,
                                   double b2)
    {
        double finite = 0.;
        double infinite = 0.; // the signed sum of the weights of the infinite values
        bool nan = false;
        const auto add = [&](double weight, double v) {
            if ( std::isnan(v) ) {
                nan = true;
            } else if ( std::isinf(v) ) {
                infinite += (v > 0.) ? weight : -weight;
            } else {
                finite += weight * v;
            }
        };
        add(w1, a1);
        add(-w1, b1);
        if (w0 != 0.) { // Simple reads no side pixel
            add(w0, a0);
            add(-w0, b0);
            add(w0, a2);
            add(-w0, b2);
        }
        if (nan) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        if (infinite != 0.) {
            return (infinite > 0.) ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity();
        }

        return finite;
    }

    // The gradient of a 3x3 detector (edgeDetectFilterIs3x3()), Neumann boundary conditions as CImg's
    // get_gradient(): the differences across the pixel, x (columns x+1 minus x-1) and y (rows y+1 minus y-1),
    // weighted along the other axis by Simple's (0, 1/2, 0), Sobel's (1, 2, 1), Prewitt's (1, 1, 1) or the
    // Rotation Invariant (a, b, a) of get_gradient(); Sobel and Prewitt divided by 8 and 6 if normalize, so that
    // a ramp of slope 1 gives 1 as with the other filters. Computed in double and rounded once: in float, two
    // weighted values near FLT_MAX overflowed to infinities of opposite signs, whose sum was NaN where the compiler
    // made no fused multiply-add (#690); other results change only by their rounding. Where infinities cancel
    // (inf - inf), the gradient is their limit (gradient3x3Limit()) instead of NaN (#753): e.g. 0 inside the
    // infinite plateau that a blur makes of an infinite pixel, and +-inf at its edges.
    static CImgList<T> gradient3x3(const CImg<T>& img,
                                   EdgeDetectFilterEnum filter,
                                   bool normalize)
    {
        double w0 = 1.; // the weight of the side rows (or columns)
        double w1 = 1.; // the weight of the centre row (or column)
        double norm = 1.;
        switch (filter) {
            case eEdgeDetectFilterSimple:
                w0 = 0.;
                norm = 2.;
                break;
            case eEdgeDetectFilterSobel:
                w1 = 2.;
                norm = normalize ? 8. : 1.;
                break;
            case eEdgeDetectFilterPrewitt:
                norm = normalize ? 6. : 1.;
                break;
            case eEdgeDetectFilterRotationInvariant:
                // the float constants of get_gradient()
                w0 = static_cast<float>( 0.25f * ( 2 - std::sqrt(2.f) ) );
                w1 = static_cast<float>( 0.5f * (std::sqrt(2.f) - 1) );
                break;
            default:
                assert(false);
                break;
        }
        CImgList<T> grad(2, img.width(), img.height(), img.depth(), img.spectrum(), (T)0);
        const int w = img.width();
        const int h = img.height();
        const int nRows = h * img.depth() * img.spectrum();
        // every row of every channel in parallel (OpenMP), from 65536 pixels in all
        cimg_pragma_openmp(parallel for cimg_openmp_if_size(static_cast<double>(w) * nRows, 65536.))
        for (int r = 0; r < nRows; ++r) {
            const int y = r % h;
            const int z = (r / h) % img.depth();
            const int c = r / (h * img.depth());
            const int yp = (std::max)(y - 1, 0);
            const int yn = (std::min)(y + 1, h - 1);
            const auto I = [&](int i, int j) { return static_cast<double>( img(i, j, z, c) ); };
            for (int x = 0; x < w; ++x) {
                const int xp = (std::max)(x - 1, 0);
                const int xn = (std::min)(x + 1, w - 1);
                double gx = w1 * ( I(xn, y) - I(xp, y) );
                double gy = w1 * ( I(x, yn) - I(x, yp) );
                if (w0 != 0.) { // Simple reads no side pixel, not even an infinite one
                    gx += w0 * ( ( I(xn, yp) - I(xp, yp) ) + ( I(xn, yn) - I(xp, yn) ) );
                    gy += w0 * ( ( I(xp, yn) - I(xp, yp) ) + ( I(xn, yn) - I(xn, yp) ) );
                }
                // NaN only from a NaN pixel, or from infinities that cancel (the plain sum is kept elsewhere)
                if ( std::isnan(gx) ) {
                    gx = gradient3x3Limit( w1, I(xn, y), I(xp, y), w0, I(xn, yp), I(xp, yp), I(xn, yn), I(xp, yn) );
                }
                if ( std::isnan(gy) ) {
                    gy = gradient3x3Limit( w1, I(x, yn), I(x, yp), w0, I(xp, yn), I(xp, yp), I(xn, yn), I(xn, yp) );
                }
                grad[0](x, y, z, c) = static_cast<T>(gx / norm);
                grad[1](x, y, z, c) = static_cast<T>(gy / norm);
            }
        }

        return grad;
    }

    static double parabola(double Ip, double Ic, double In, double alpha)
    {
        /* equation of the parabola:
         y = f(x) = ax^2 + bx + c
         with:
         In = f(1) = a + b + c
         Ip = f(-1) = a - b - c
         Ic = f(0) = c
         
         so that
         */
        double a = ((In-Ic) + (Ip -Ic) ) / 2;
        double b = (In - Ip) / 2;
        double c = Ic;
        return a * alpha * alpha + b * alpha + c;
    }

    // maximul value of the parabola
    static double parabola_maxval(double Ip, double Ic, double In)
    {
        /* equation of the parabola:
         y = f(x) = ax^2 + bx + c
         with:
         In = f(1) = a + b + c
         Ip = f(-1) = a - b - c
         Ic = f(0) = c

         so that
         */
        double a = ((In-Ic) + (Ip -Ic) ) / 2;
        double b = (In - Ip) / 2;
        double c = Ic;
        /*
         The extremum is obtained for x such that f'(x) = 2ax + b = 0 => x = -b/2a
         The value at the extremum is
         */
        return c - b * b / (4*a);
    }

    void nms(cimg_library::CImg<cimgpix_t>& cimg,
             const cimg_library::CImg<cimgpix_t>& gx,
             const cimg_library::CImg<cimgpix_t>& gy,
             bool separate)
    {
        int cmax = separate ? cimg.spectrum() : 1;
        const cimg_library::CImg<cimgpix_t> I(cimg, /* is_shared=*/false); // copy input image
        cimg_forXY(cimg, x, y) {
            if ( x == 0 || x == (cimg.width() - 1) || y == 0 || y == (cimg.height() - 1) ) {
                cimg_forC(cimg, c) {
                    cimg(x,y,0,c) = 0.;
                }
                continue;
            }
            for (int c = 0; c < cmax; ++c) {
                cimgpix_t gradx = gx(x,y,0,c);
                cimgpix_t grady = gy(x,y,0,c);
                if (gradx == 0. && grady == 0.) {
                    // suppress the non-maximum
                    if (separate) {
                        cimg(x,y,0,c) = 0.;
                    } else {
                        cimg_forC(cimg, c1) {
                            cimg(x,y,0,c1) = 0.;
                        }
                    }
                    continue;
                }
                bool horiz = std::abs(gradx) >= std::abs(grady);
                // the values that are used for gradient magnitude interp
                cimgpix_t Ipp, Ipc, Ipn, Inp, Inc, Inn;
                if (horiz) {
                    Ipp = I(x-1,y-1,0,c);
                    Ipc = I(x-1,y  ,0,c);
                    Ipn = I(x-1,y+1,0,c);
                    Inp = I(x+1,y-1,0,c);
                    Inc = I(x+1,y  ,0,c);
                    Inn = I(x+1,y+1,0,c);
                } else {
                    // switch to the horizontal gradient case
                    std::swap(gradx, grady);
                    Ipp = I(x-1,y-1,0,c);
                    Ipc = I(x,  y-1,0,c);
                    Ipn = I(x+1,y-1,0,c);
                    Inp = I(x-1,y+1,0,c);
                    Inc = I(x,  y+1,0,c);
                    Inn = I(x+1,y+1,0,c);
                }
                // in [-1,1] for finite gradients, and +-0 if only gradx (the larger one) is infinite; NaN if a
                // gradient (from the pixels) is NaN, or if both are infinite: then the local-maximum test
                // below fails, so that the pixel is suppressed (no int conversion)
                double alpha = grady / gradx;
                // parabolic interpolation of the image values
                double Ip = parabola(Ipp, Ipc, Ipn, -alpha);
                double In = parabola(Inp, Inc, Inn, +alpha);
                double Ic = I(x,y,0,c);
                if (Ip < Ic && Ic >= In) {
                    // local maximum. If we were doing subpixel edge detection, we would interpolate the position here
                    // (see [Devernay1995])
                    // compute maximum value
                    double Imax = parabola_maxval(Ip, Ic, In);
                    if (separate) {
                        cimg(x,y,0,c) = static_cast<T>(Imax);
                    } else {
                        cimg_forC(cimg, c1) {
                            cimg(x,y,0,c1) = static_cast<T>(Imax);
                        }
                    }
                } else {
                    // suppress the non-maximum
                    if (separate) {
                        cimg(x,y,0,c) = 0.;
                    } else {
                        cimg_forC(cimg, c1) {
                            cimg(x,y,0,c1) = 0.;
                        }
                    }
                }
            }
        }
    }


private:

    // params
    const BlurPluginEnum _blurPlugin;
    const bool _edgeDetectRMSSignFix; // EdgeDetect versions < 5 never flipped the gradient sign in RMS mode
    const bool _sharpenSoftenMinMax; // Sharpen and Soften version 5: Minimum and Maximum parameters
    const bool _erodeBlurGaussian; // ErodeBlur version 5: FIR Gaussian blur and its thresholds (erodeBlurGeometry())
    const FilterEnum _lastFilter; // the last Filter option of this plug-in and version (FIR Gaussian, or Quadratic)
    const bool _edgeDetectV5; // EdgeDetect version 5: the Sum multichannel operation, and the version 5 defaults
    const bool _edgeDetectWrapper; // EdgeDetectWrapper: EdgeDetect version 5 with a pre-blur and a post-erosion
    const bool _laplacianSizeZeroIdentity; // Laplacian version 5: a Size of 0 leaves the image unchanged
    const bool _gpuRender; // hasGPURender(): renders on the GPU (renderGPU()) where updateGPUSupport() declares it
    DoubleParam *_sharpenSoftenAmount;
    DoubleParam *_sharpenSoftenMinimum;
    DoubleParam *_sharpenSoftenMaximum;
    Double2DParam *_size;
    DoubleParam *_erodeSize;
    Double2DParam *_erodeSize2D; // version 5
    IntParam *_erodeQuality; // version 5
    IntParam *_blurQuality; // Blur version 5
    DoubleParam *_erodeBlur;
    BooleanParam *_uniform;
    IntParam *_orderX;
    IntParam *_orderY;
    DoubleParam *_bloomRatio;
    IntParam *_bloomCount;
    BooleanParam *_edgeExtendPremult;
    DoubleParam *_edgeExtendSize;
    IntParam *_edgeExtendCount;
    BooleanParam *_edgeExtendUnpremult;
    ChoiceParam *_colorspace;
    ChoiceParam *_boundary;
    ChoiceParam *_filter;
    ChoiceParam *_edgeDetectFilter;
    ChoiceParam *_edgeDetectMultiChannel;
    DoubleParam *_edgeDetectBlur;
    DoubleParam *_edgeDetectErode;
    BooleanParam *_edgeDetectNMS;
    DoubleParam *_edgeDetectThreshold;
    ChoiceParam *_edgeDetectOutput;
    BooleanParam *_edgeDetectNormalize; // version 5
    Double2DParam *_edgeDetectWrapperBlur; // EdgeDetectWrapper: the pre-blur sizes (instead of _edgeDetectBlur)
    IntParam *_edgeDetectWrapperBlurQuality;
    BooleanParam *_expandRoD;
    BooleanParam *_cropToFormat;
    DoubleParam *_alphaThreshold;
};


void
CImgBlurPlugin::describe(ImageEffectDescriptor& desc,
                         int majorVersion,
                         int /*minorVersion*/,
                         BlurPluginEnum blurPlugin)
{
    if ( majorVersion < latestMajorVersion(blurPlugin) ) {
        desc.setIsObsolete(true);
    }
    // basic labels
    switch (blurPlugin) {
    case eBlurPluginBlur:
        desc.setLabel(kPluginName);
        desc.setPluginDescription(kPluginDescription);
        break;
    case eBlurPluginLaplacian:
        desc.setLabel(kPluginNameLaplacian);
        desc.setPluginDescription(kPluginDescriptionLaplacian);
        break;
   case eBlurPluginSharpen:
        desc.setLabel(kPluginNameSharpen);
        desc.setPluginDescription(kPluginDescriptionSharpen);
        break;
   case eBlurPluginSoften:
        desc.setLabel(kPluginNameSoften);
        desc.setPluginDescription(kPluginDescriptionSoften);
        break;
    case eBlurPluginChromaBlur:
        desc.setLabel(kPluginNameChromaBlur);
        desc.setPluginDescription(kPluginDescriptionChromaBlur);
        break;
    case eBlurPluginBloom:
        desc.setLabel(kPluginNameBloom);
        desc.setPluginDescription(kPluginDescriptionBloom);
        break;
    case eBlurPluginErodeBlur:
        desc.setLabel(kPluginNameErodeBlur);
        desc.setPluginDescription( (majorVersion >= kPluginVersionMajorErodeBlur) ? kPluginDescriptionErodeBlur : kPluginDescriptionErodeBlurV4 );
        break;
    case eBlurPluginEdgeExtend:
        desc.setLabel(kPluginNameEdgeExtend);
        desc.setPluginDescription(kPluginDescriptionEdgeExtend);
        break;
    case eBlurPluginEdgeDetect:
        desc.setLabel(kPluginNameEdgeDetect);
        desc.setPluginDescription( (majorVersion >= kPluginVersionMajorEdgeDetect) ? kPluginDescriptionEdgeDetect : kPluginDescriptionEdgeDetectV4 );
        break;
    case eBlurPluginEdgeDetectWrapper:
        desc.setLabel(kPluginNameEdgeDetectWrapper);
        desc.setPluginDescription(kPluginDescriptionEdgeDetectWrapper);
        break;
    }
    desc.setPluginGrouping(kPluginGrouping);

    // add supported context
    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);

    // add supported pixel depths
    //desc.addSupportedBitDepth(eBitDepthUByte);
    //desc.addSupportedBitDepth(eBitDepthUShort);
    desc.addSupportedBitDepth(eBitDepthFloat);

    // set a few flags
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(kHostFrameThreading);
    desc.setSupportsMultiResolution(kSupportsMultiResolution);
    desc.setSupportsTiles(kSupportsTiles);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(true);
    desc.setSupportsMultipleClipPARs(kSupportsMultipleClipPARs);
    desc.setSupportsMultipleClipDepths(kSupportsMultipleClipDepths);
    desc.setRenderThreadSafety(kRenderThreadSafety);
    if ( hasGPURender(blurPlugin, majorVersion) ) {
        // renders on the GPU (renderGPU())
        ofxsGPUDescribe( desc, gpuApis() );
    }
}

void
CImgBlurPlugin::describeInContext(ImageEffectDescriptor& desc,
                                  ContextEnum context,
                                  int majorVersion,
                                  int /*minorVersion*/,
                                  BlurPluginEnum blurPlugin)
{
    // EdgeDetectWrapper: the params of EdgeDetect version 5, with its own pre-blur and post-erosion params
    const bool edgeDetectWrapper = (blurPlugin == eBlurPluginEdgeDetectWrapper);
    majorVersion = innerMajorVersion(blurPlugin, majorVersion);
    blurPlugin = innerBlurPlugin(blurPlugin);

    // create the clips and params

    bool processRGB;
    bool processAlpha;
    if (blurPlugin == eBlurPluginErodeBlur) {
        processRGB = false;
        processAlpha = true;
    } else if (blurPlugin == eBlurPluginEdgeDetect) {
        processRGB = true;
        processAlpha = false;
    } else {
        processRGB = true;
        if ( majorVersion >= 4 ) {
            processAlpha = true;
        } else {
            processAlpha = false; // wrong default before 3.1
        }
    }

    PageParamDescriptor *page = CImgBlurPlugin::describeInContextClips(desc, context,
                                                                            kSupportsRGBA,
                                                                            (blurPlugin == eBlurPluginEdgeExtend) ? false : kSupportsRGB,
                                                                            (blurPlugin == eBlurPluginEdgeExtend || blurPlugin == eBlurPluginChromaBlur) ? false : kSupportsXY,
                                                                            (blurPlugin == eBlurPluginEdgeExtend || blurPlugin == eBlurPluginChromaBlur) ? false : kSupportsAlpha,
                                                                            kSupportsTiles);
    // EdgeDetect: the edge detection filter comes before the channels (#388)
    if (blurPlugin == eBlurPluginEdgeDetect) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamEdgeDetectFilter);
        param->setLabel(kParamEdgeDetectFilterLabel);
        param->setHint( (majorVersion >= kPluginVersionMajorEdgeDetect) ? kParamEdgeDetectFilterHint : kParamEdgeDetectFilterHintV4 );
        assert(param->getNOptions() == eEdgeDetectFilterSimple);
        param->appendOption(kParamEdgeDetectFilterOptionSimple);
        assert(param->getNOptions() == eEdgeDetectFilterSobel);
        param->appendOption(kParamEdgeDetectFilterOptionSobel);
        assert(param->getNOptions() == eEdgeDetectFilterRotationInvariant);
        param->appendOption(kParamEdgeDetectFilterOptionRotationInvariant);
        assert(param->getNOptions() == eEdgeDetectFilterQuasiGaussian);
        param->appendOption(kParamEdgeDetectFilterOptionQuasiGaussian);
        assert(param->getNOptions() == eEdgeDetectFilterGaussian);
        param->appendOption(kParamEdgeDetectFilterOptionGaussian);
        assert(param->getNOptions() == eEdgeDetectFilterBox);
        param->appendOption(kParamEdgeDetectFilterOptionBox);
        assert(param->getNOptions() == eEdgeDetectFilterTriangle);
        param->appendOption(kParamEdgeDetectFilterOptionTriangle);
        assert(param->getNOptions() == eEdgeDetectFilterQuadratic);
        param->appendOption(kParamEdgeDetectFilterOptionQuadratic);
        assert(param->getNOptions() == eEdgeDetectFilterPrewitt);
        param->appendOption(kParamEdgeDetectFilterOptionPrewitt);
        param->setDefault( (int)( (majorVersion >= kPluginVersionMajorEdgeDetect) ? kParamEdgeDetectFilterDefault : kParamEdgeDetectFilterDefaultV4 ) );
        if (page) {
            page->addChild(*param);
        }
    }
    // EdgeDetect version 5: Normalize (the Sobel and Prewitt kernels), after the filter (version 4
    // always normalizes them)
    if (blurPlugin == eBlurPluginEdgeDetect && majorVersion >= kPluginVersionMajorEdgeDetect) {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeDetectNormalize);
        param->setLabel(kParamEdgeDetectNormalizeLabel);
        param->setHint(kParamEdgeDetectNormalizeHint);
        param->setDefault(false);
        if (page) {
            page->addChild(*param);
        }
    }
    CImgBlurPlugin::describeProcessParams(desc, page, processRGB, processAlpha,
                                          /*processIsSecret=*/ (blurPlugin == eBlurPluginEdgeExtend));
    // EdgeDetect: the threshold comes after the channels, as in the node of the same name (issue #314)
    if (blurPlugin == eBlurPluginEdgeDetect) {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEdgeDetectThreshold);
        param->setLabel(kParamEdgeDetectThresholdLabel);
        param->setHint( edgeDetectWrapper ? kParamEdgeDetectWrapperThresholdHint :
                        (majorVersion >= kPluginVersionMajorEdgeDetect) ? kParamEdgeDetectThresholdHint : kParamEdgeDetectThresholdHintV4 );
        // at least 0, as in the reference host, EdgeDetectWrapper included (the edge values are not negative, so
        // a negative threshold removes no edge, as 0)
        param->setRange(0., DBL_MAX);
        // version 5: the Sobel and Prewitt edges are not normalized (e.g. Sobel with Sum gives 12 next
        // to a unit step in R, G and B); the slider is the reference's, 0 to 5
        param->setDisplayRange(0., (majorVersion >= kPluginVersionMajorEdgeDetect) ? 5. : 1.);
        param->setDefault(0.);
        if (page) {
            page->addChild(*param);
        }
    }
    // EdgeDetect version 5: the output comes after the threshold, as in the node of the same name (issue #314)
    if (blurPlugin == eBlurPluginEdgeDetect && majorVersion >= kPluginVersionMajorEdgeDetect) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamEdgeDetectOutput);
        param->setLabel(kParamEdgeDetectOutputLabel);
        param->setHint(kParamEdgeDetectOutputHint);
        assert(param->getNOptions() == eEdgeDetectOutputProcessed);
        param->appendOption(kParamEdgeDetectOutputOptionProcessed);
        assert(param->getNOptions() == eEdgeDetectOutputAlpha);
        param->appendOption(kParamEdgeDetectOutputOptionAlpha);
        param->setDefault( (int)kParamEdgeDetectOutputDefault );
        desc.addClipPreferencesSlaveParam(*param); // the Alpha output of an RGB input is RGBA
        if (page) {
            page->addChild(*param);
        }
    }
    if ( hasSharpenMinMax(blurPlugin, majorVersion) ) {
        // Minimum and Maximum (version 5): any value, as in the reference (a negative Maximum gives a
        // constant change of -Maximum against the sign of the difference)
        auto defineMinMax = [&](const char* name, const char* label, const char* hint, double defaultValue) {
            DoubleParamDescriptor *param = desc.defineDoubleParam(name);
            param->setLabel(label);
            param->setHint(hint);
            param->setDisplayRange(0., 1.);
            param->setDefault(defaultValue);
            if (page) {
                page->addChild(*param);
            }
        };
        defineMinMax(kParamSharpenSoftenMinimum, kParamSharpenSoftenMinimumLabel, kParamSharpenSoftenMinimumHint,
                     kParamSharpenSoftenMinimumDefault);
        defineMinMax(kParamSharpenSoftenMaximum, kParamSharpenSoftenMaximumLabel, kParamSharpenSoftenMaximumHint,
                     kParamSharpenSoftenMaximumDefault);
    }
    if (blurPlugin == eBlurPluginSharpen ||
        blurPlugin == eBlurPluginSoften) {
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamSharpenSoftenAmount);
            param->setLabel(kParamSharpenSoftenAmountLabel);
            param->setHint(blurPlugin == eBlurPluginSharpen ? kParamSharpenAmountHint : kParamSoftenAmountHint);
            param->setDisplayRange(0., 1.);
            param->setDefault(blurPlugin == eBlurPluginSharpen ? 1. : 0.5);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (blurPlugin == eBlurPluginErodeBlur) {
        if (majorVersion >= kPluginVersionMajorErodeBlur) {
            // version 5: per axis (#491)
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamErodeSize);
            param->setLabel(kParamErodeSizeLabel);
            param->setHint(kParamErodeSizeHint);
            param->setDoubleType(eDoubleTypeXY);
            param->setDisplayRange(-100, -100, 100, 100);
            param->setDefault(-1, -1);
            param->setDigits(1);
            param->setIncrement(0.1);
            if (page) {
                page->addChild(*param);
            }
        } else {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamErodeSize);
            param->setLabel(kParamErodeSizeLabel);
            param->setHint(kParamErodeSizeHintV4);
            param->setDisplayRange(-100, 100);
            param->setDefault(-1);
            param->setDigits(1);
            param->setIncrement(0.1);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamErodeBlur);
            param->setLabel(kParamErodeBlurLabel);
            param->setHint( (majorVersion >= kPluginVersionMajorErodeBlur) ? kParamErodeBlurHint : kParamErodeBlurHintV4 );
            // version 5: any value (a negative Blur below the step's is the step, erodeBlurRemap())
            param->setRange( (majorVersion >= kPluginVersionMajorErodeBlur) ? -DBL_MAX : -0.5, DBL_MAX );
            param->setDisplayRange(0, 1);
            param->setDefault(0);
            param->setDigits(1);
            param->setIncrement(0.1);
            if (page) {
                page->addChild(*param);
            }
        }
        if (majorVersion >= kPluginVersionMajorErodeBlur) {
            // version 5 (#490)
            IntParamDescriptor *param = desc.defineIntParam(kParamErodeQuality);
            param->setLabel(kParamErodeQualityLabel);
            param->setHint(kParamErodeQualityHint);
            param->setRange(INT_MIN, INT_MAX); // below 0: as 0; the Size bounds the cost
            param->setDisplayRange(0, 100);
            param->setDefault(kParamErodeQualityDefault);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (blurPlugin == eBlurPluginEdgeExtend) {
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeExtendPremult);
            param->setLabel(kParamEdgeExtendPremultLabel);
            param->setHint(kParamEdgeExtendPremultHint);
            param->setDefault(false);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEdgeExtendSize);
            param->setLabel(kParamEdgeExtendSizeLabel);
            param->setHint(kParamEdgeExtendSizeHint);
            param->setRange(0, DBL_MAX);
            param->setDisplayRange(0, 100);
            param->setDefault(20.);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            IntParamDescriptor *param = desc.defineIntParam(kParamEdgeExtendCount);
            param->setLabel(kParamEdgeExtendCountLabel);
            param->setHint(kParamEdgeExtendCountHint);
            param->setRange(1, INT_MAX);
            param->setDisplayRange(1, 10);
            param->setDefault(kParamEdgeExtendCountDefault);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeExtendUnpremult);
            param->setLabel(kParamEdgeExtendUnpremultLabel);
            param->setHint(kParamEdgeExtendUnpremultHint);
            param->setDefault(false);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (blurPlugin == eBlurPluginBlur ||
        blurPlugin == eBlurPluginLaplacian ||
        blurPlugin == eBlurPluginSharpen ||
        blurPlugin == eBlurPluginSoften ||
        blurPlugin == eBlurPluginChromaBlur ||
        blurPlugin == eBlurPluginBloom) {
        {
            Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamSize);
            param->setLabel(kParamSizeLabel);
            param->setHint(kParamSizeHint);
            // up to 1000 pixels either way: the render pads the input region by the size (its memory grows with it)
            param->setRange(-1000, -1000, 1000, 1000);
            if (blurPlugin == eBlurPluginChromaBlur) {
                param->setDisplayRange(0, 0, 10, 10);
            } else {
                param->setDisplayRange(0, 0, 100, 100);
            }
            if (blurPlugin == eBlurPluginLaplacian || blurPlugin == eBlurPluginSharpen || blurPlugin == eBlurPluginSoften) {
                param->setDefault(kParamSizeDefaultLaplacian, kParamSizeDefaultLaplacian);
            } else {
                param->setDefault(kParamSizeDefault, kParamSizeDefault);
            }
            param->setDoubleType(eDoubleTypeXY);
            param->setDigits(1);
            param->setIncrement(0.1);
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamUniform);
            param->setLabel(kParamUniformLabel);
            param->setHint(kParamUniformHint);
            // uniform parameter is false by default on Natron
            // https://github.com/MrKepzie/Natron/issues/1204
            param->setDefault(!getImageEffectHostDescription()->isNatron);
            if (page) {
                page->addChild(*param);
            }
        }
    }

    if (blurPlugin == eBlurPluginBlur) {
        {
            IntParamDescriptor *param = desc.defineIntParam(kParamOrderX);
            param->setLabel(kParamOrderXLabel);
            param->setHint(kParamOrderXHint);
            param->setRange(0, 2);
            param->setDisplayRange(0, 2);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            IntParamDescriptor *param = desc.defineIntParam(kParamOrderY);
            param->setLabel(kParamOrderYLabel);
            param->setHint(kParamOrderYHint);
            param->setRange(0, 2);
            param->setDisplayRange(0, 2);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (blurPlugin == eBlurPluginBloom) {
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamBloomRatio);
            param->setLabel(kParamBloomRatioLabel);
            param->setHint(kParamBloomRatioHint);
            param->setRange(1., DBL_MAX);
            param->setDisplayRange(1., 4.);
            param->setDefault(kParamBloomRatioDefault);
            if (page) {
                page->addChild(*param);
            }
        }
        {
            IntParamDescriptor *param = desc.defineIntParam(kParamBloomCount);
            param->setLabel(kParamBloomCountLabel);
            param->setHint(kParamBloomCountHint);
            param->setRange(1, INT_MAX);
            param->setDisplayRange(1, 10);
            param->setDefault(kParamBloomCountDefault);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    if (blurPlugin == eBlurPluginChromaBlur) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamColorspace);
        param->setLabel(kParamColorspaceLabel);
        param->setHint(kParamColorspaceHint);
        assert(param->getNOptions() == eColorspaceRec709);
        param->appendOption(kParamColorspaceOptionRec709);
        assert(param->getNOptions() == eColorspaceRec2020);
        param->appendOption(kParamColorspaceOptionRec2020);
        assert(param->getNOptions() == eColorspaceACESAP0);
        param->appendOption(kParamColorspaceOptionACESAP0);
        assert(param->getNOptions() == eColorspaceACESAP1);
        param->appendOption(kParamColorspaceOptionACESAP1);
        param->setDefault( (int)eColorspaceRec709 );
        if (page) {
            page->addChild(*param);
        }
    }

    if (blurPlugin == eBlurPluginBlur ||
        blurPlugin == eBlurPluginBloom) {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamBoundary);
        param->setLabel(kParamBoundaryLabel);
        param->setHint(kParamBoundaryHint);
        assert(param->getNOptions() == eBoundaryDirichlet && param->getNOptions() == 0);
        param->appendOption(kParamBoundaryOptionDirichlet);
        assert(param->getNOptions() == eBoundaryNeumann && param->getNOptions() == 1);
        param->appendOption(kParamBoundaryOptionNeumann);
        //assert(param->getNOptions() == eBoundaryPeriodic && param->getNOptions() == 2);
        //param->appendOption(kParamBoundaryOptionPeriodic, kParamBoundaryOptionPeriodicHint);
        if (blurPlugin == eBlurPluginLaplacian || blurPlugin == eBlurPluginSharpen || blurPlugin == eBlurPluginSoften) {
            // coverity[dead_error_line]
            param->setDefault( (int)kParamBoundaryDefaultLaplacian );
        } else if (blurPlugin == eBlurPluginBloom) {
            // coverity[dead_error_line]
            param->setDefault( (int)kParamBoundaryDefaultBloom );
        } else if (blurPlugin == eBlurPluginEdgeExtend) {
            // coverity[dead_error_line]
            param->setDefault( (int)kParamBoundaryDefaultEdgeExtend );
        } else {
            // coverity[dead_error_line]
            param->setDefault( (int)kParamBoundaryDefault );
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if (blurPlugin == eBlurPluginBlur ||
        blurPlugin == eBlurPluginLaplacian ||
        blurPlugin == eBlurPluginSharpen ||
        blurPlugin == eBlurPluginSoften ||
        blurPlugin == eBlurPluginChromaBlur ||
        blurPlugin == eBlurPluginBloom ||
        blurPlugin == eBlurPluginEdgeExtend) { // all except EdgeDetect and ErodeBlur
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamFilter);
        param->setLabel(kParamFilterLabel);
        if ( !hasFIRGaussian(blurPlugin, majorVersion) ) {
            param->setHint(kParamFilterHint);
        } else if (blurPlugin == eBlurPluginBlur) {
            param->setHint(kParamFilterHintBlurSampled);
        } else {
            param->setHint(kParamFilterHintFIRSampled);
        }
        assert(param->getNOptions() == eFilterQuasiGaussian && param->getNOptions() == 0);
        param->appendOption(kParamFilterOptionQuasiGaussian);
        assert(param->getNOptions() == eFilterGaussian && param->getNOptions() == 1);
        param->appendOption(kParamFilterOptionGaussian);
        assert(param->getNOptions() == eFilterBox && param->getNOptions() == 2);
        param->appendOption(kParamFilterOptionBox);
        assert(param->getNOptions() == eFilterTriangle && param->getNOptions() == 3);
        param->appendOption(kParamFilterOptionTriangle);
        assert(param->getNOptions() == eFilterQuadratic && param->getNOptions() == 4);
        param->appendOption(kParamFilterOptionQuadratic);
        if ( hasFIRGaussian(blurPlugin, majorVersion) ) {
            assert(param->getNOptions() == eFilterGaussianFIR && param->getNOptions() == 5);
            param->appendOption(kParamFilterOptionGaussianFIR);
            param->setDefault( (int)kParamFilterDefaultFIR );
        } else if (blurPlugin == eBlurPluginBloom) {
            param->setDefault( (int)kParamFilterDefaultBloom );
        } else if (blurPlugin == eBlurPluginEdgeExtend) {
            param->setDefault( (int)kParamFilterDefaultEdgeExtend );
        } else {
            param->setDefault( (int)kParamFilterDefault );
        }
        if (page) {
            page->addChild(*param);
        }
    }
    if ( hasFIRGaussian(blurPlugin, majorVersion) ) {
        // Blur version 5
        IntParamDescriptor *param = desc.defineIntParam(kParamErodeQuality);
        param->setLabel(kParamErodeQualityLabel);
        param->setHint( (blurPlugin == eBlurPluginBlur) ? kParamBlurQualityHint : kParamFIRQualityHint );
        param->setRange(INT_MIN, INT_MAX); // below 0: as 0; the Size bounds the cost
        param->setDisplayRange(0, 100);
        param->setDefault(kParamBlurQualityDefault);
        if (page) {
            page->addChild(*param);
        }
    }
    if (blurPlugin == eBlurPluginEdgeDetect) {
        {
            ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamEdgeDetectMultiChannel);
            param->setLabel(kParamEdgeDetectMultiChannelLabel);
            const bool v5 = (majorVersion >= kPluginVersionMajorEdgeDetect);
            param->setHint(v5 ? kParamEdgeDetectMultiChannelHint : kParamEdgeDetectMultiChannelHintV4);
            assert(param->getNOptions() == eEdgeDetectMultiChannelSeparate);
            if (v5) {
                param->appendOption(kParamEdgeDetectMultiChannelOptionSeparate);
            } else {
                param->appendOption(kParamEdgeDetectMultiChannelOptionSeparateV4);
            }
            assert(param->getNOptions() == eEdgeDetectMultiChannelRMS);
            param->appendOption(kParamEdgeDetectMultiChannelOptionRMS);
            assert(param->getNOptions() == eEdgeDetectMultiChannelMax);
            param->appendOption(kParamEdgeDetectMultiChannelOptionMax);
            assert(param->getNOptions() == eEdgeDetectMultiChannelTensor);
            param->appendOption(kParamEdgeDetectMultiChannelOptionTensor);
            if (v5) {
                assert(param->getNOptions() == eEdgeDetectMultiChannelSum);
                param->appendOption(kParamEdgeDetectMultiChannelOptionSum);
            }
            param->setDefault( (int)(v5 ? kParamEdgeDetectMultiChannelDefault : kParamEdgeDetectMultiChannelDefaultV4) );
            if (page) {
                page->addChild(*param);
            }
        }
        if (edgeDetectWrapper) {
            describeInContextEdgeDetectWrapper(desc, page);
        } else {
            {
                DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEdgeDetectBlur);
                param->setLabel(kParamEdgeDetectBlurLabel);
                param->setHint(kParamEdgeDetectBlurHint);
                param->setRange(0., DBL_MAX);
                param->setDisplayRange(0., 100.);
                param->setDefault(0);
                param->setDigits(1);
                param->setIncrement(0.1);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEdgeDetectErode);
                param->setLabel(kParamEdgeDetectErodeLabel);
                param->setHint(kParamEdgeDetectErodeHint);
                param->setDisplayRange(-10, 10);
                param->setDefault(0);
                param->setDigits(1);
                param->setIncrement(0.1);
                if (page) {
                    page->addChild(*param);
                }
            }
            {
                BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeDetectNMS);
                param->setLabel(kParamEdgeDetectNMSLabel);
                param->setHint(kParamEdgeDetectNMSHint);
                if (page) {
                    page->addChild(*param);
                }
            }
        }
    }
    if (blurPlugin == eBlurPluginBlur ||
        blurPlugin == eBlurPluginBloom ||
        blurPlugin == eBlurPluginErodeBlur ||
        blurPlugin == eBlurPluginEdgeExtend ||
        blurPlugin == eBlurPluginEdgeDetect) {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamExpandRoD);
        param->setLabel(kParamExpandRoDLabel);
        param->setHint(kParamExpandRoDHint);
        param->setDefault(blurPlugin != eBlurPluginBloom); // the expanded RoD of Bloom may be very large
#ifdef OFX_EXTENSIONS_NATRON
        if (getImageEffectHostDescription()->isNatron) {
            param->setLayoutHint(eLayoutHintNoNewLine); // on the same line as crop to format
        }
#endif
        if (page) {
            page->addChild(*param);
        }
    }
#ifdef OFX_EXTENSIONS_NATRON
    if (getImageEffectHostDescription()->isNatron) {
        if (blurPlugin != eBlurPluginChromaBlur && blurPlugin != eBlurPluginLaplacian && blurPlugin != eBlurPluginSharpen && blurPlugin != eBlurPluginSoften) {
            BooleanParamDescriptor *param = desc.defineBooleanParam(kParamCropToFormat);
            param->setLabel(kParamCropToFormatLabel);
            param->setHint(kParamCropToFormatHint);
            param->setDefault(true);
            if (page) {
                page->addChild(*param);
            }
        }
    }
#endif
    if (blurPlugin == eBlurPluginBlur || blurPlugin == eBlurPluginBloom) {
        {
            DoubleParamDescriptor *param = desc.defineDoubleParam(kParamAlphaThreshold);
            param->setLabel(kParamAlphaThresholdLabel);
            param->setHint(kParamAlphaThresholdHint);
            param->setRange(0., DBL_MAX);
            param->setDisplayRange(0., 1.);
            param->setDefault(0.);
            if (page) {
                page->addChild(*param);
            }
        }
    }
    CImgBlurPlugin::describeInContextEnd( desc, context, page, /*hasUnpremult=*/ blurPlugin != eBlurPluginEdgeExtend,
                                          /*hasMask=*/ true, ofxsPremultRuleFromMajor(majorVersion, kVersionPremultReference) );
} // CImgBlurPlugin::describeInContext

// EdgeDetectWrapper: Non-Maxima Suppression (an extra of EdgeDetect), then, in a group as in the node of the same
// name, the post-erosion size, the pre-blur size (two-dimensional) and its Quality
void
CImgBlurPlugin::describeInContextEdgeDetectWrapper(ImageEffectDescriptor& desc,
                                                   PageParamDescriptor* page)
{
    {
        BooleanParamDescriptor *param = desc.defineBooleanParam(kParamEdgeDetectNMS);
        param->setLabel(kParamEdgeDetectNMSLabel);
        param->setHint(kParamEdgeDetectWrapperNMSHint);
        if (page) {
            page->addChild(*param);
        }
    }
    GroupParamDescriptor* group = desc.defineGroupParam(kGroupEdgeDetectWrapper);
    if (group) {
        group->setLabel(kGroupEdgeDetectWrapperLabel);
        group->setOpen(true);
        if (page) {
            page->addChild(*group);
        }
    }
    {
        DoubleParamDescriptor *param = desc.defineDoubleParam(kParamEdgeDetectErode);
        param->setLabel(kParamEdgeDetectErodeLabel);
        param->setHint(kParamEdgeDetectWrapperErodeHint);
        param->setDisplayRange(-10, 10);
        param->setDefault(0);
        param->setDigits(1);
        param->setIncrement(0.1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        Double2DParamDescriptor *param = desc.defineDouble2DParam(kParamEdgeDetectBlur);
        param->setLabel(kParamEdgeDetectBlurLabel);
        param->setHint(kParamEdgeDetectWrapperBlurHint);
        // up to 1000 pixels either way, as BlurCImg's Size: a negative size is its magnitude
        param->setRange(-1000., -1000., 1000., 1000.);
        param->setDisplayRange(-100., -100., 100., 100.);
        param->setDefault(0., 0.);
        param->setDoubleType(eDoubleTypeXY);
        param->setDigits(1);
        param->setIncrement(0.1);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        IntParamDescriptor *param = desc.defineIntParam(kParamEdgeDetectWrapperBlurQuality);
        param->setLabel(kParamEdgeDetectWrapperBlurQualityLabel);
        param->setHint(kParamEdgeDetectWrapperBlurQualityHint);
        param->setRange(INT_MIN, INT_MAX); // below 0: as 0; the Blur Size bounds the cost
        param->setDisplayRange(0, 100);
        param->setDefault(kParamBlurQualityDefault);
        if (group) {
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
}

//
// CImgBlurPluginFactory
//
mDeclarePluginFactory(CImgBlurPluginFactory0, {ofxsThreadSuiteCheck();}, {});

void
CImgBlurPluginFactory0::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe( desc, getMajorVersion(), getMinorVersion() );
}

void
CImgBlurPluginFactory0::describeInContext(ImageEffectDescriptor& desc,
                                                       ContextEnum context)
{
    return CImgBlurPlugin::describeInContext( desc, context, getMajorVersion(), getMinorVersion() );
}

ImageEffect*
CImgBlurPluginFactory0::createInstance(OfxImageEffectHandle handle,
                                                    ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle);
}

mDeclarePluginFactoryVersioned(CImgBlurPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
CImgBlurPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe( desc, this->getMajorVersion(), this->getMinorVersion() );
}

template<unsigned int majorVersion>
void
CImgBlurPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                       ContextEnum context)
{
    return CImgBlurPlugin::describeInContext( desc, context, this->getMajorVersion(), this->getMinorVersion() );
}

template<unsigned int majorVersion>
ImageEffect*
CImgBlurPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                    ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginBlur, majorVersion);
}

//
// CImgLaplacianPluginFactory
//
mDeclarePluginFactoryVersioned(CImgLaplacianPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
CImgLaplacianPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginLaplacian);
}

template<unsigned int majorVersion>
void
CImgLaplacianPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                            ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginLaplacian);
}

template<unsigned int majorVersion>
ImageEffect*
CImgLaplacianPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                         ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginLaplacian, majorVersion);
}

//
// CImgChromaBlurPluginFactory
//
mDeclarePluginFactoryVersioned(CImgChromaBlurPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgChromaBlurPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginChromaBlur);
}

template<unsigned int majorVersion>
void
CImgChromaBlurPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                             ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginChromaBlur);
}

template<unsigned int majorVersion>
ImageEffect*
CImgChromaBlurPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                          ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginChromaBlur, majorVersion);
}

//
// CImgBloomPluginFactory
//
mDeclarePluginFactoryVersioned(CImgBloomPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgBloomPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginBloom);
}

template<unsigned int majorVersion>
void
CImgBloomPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                        ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginBloom);
}

template<unsigned int majorVersion>
ImageEffect*
CImgBloomPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                     ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginBloom, majorVersion);
}

//
// CImgErodeBlurPluginFactory
//
mDeclarePluginFactoryVersioned(CImgErodeBlurPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
CImgErodeBlurPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginErodeBlur);
}

template<unsigned int majorVersion>
void
CImgErodeBlurPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                            ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginErodeBlur);
}

template<unsigned int majorVersion>
ImageEffect*
CImgErodeBlurPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                         ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginErodeBlur, majorVersion);
}

//
// CImgSharpenPluginFactory
//
mDeclarePluginFactoryVersioned(CImgSharpenPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
CImgSharpenPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginSharpen);
}

template<unsigned int majorVersion>
void
CImgSharpenPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                          ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginSharpen);
}

template<unsigned int majorVersion>
ImageEffect*
CImgSharpenPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                       ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginSharpen, majorVersion);
}

//
// CImgSoftenPluginFactory
//
mDeclarePluginFactoryVersioned(CImgSoftenPluginFactory, {ofxsThreadSuiteCheck(); ofxsGPULoad();}, {ofxsGPUUnload();});

template<unsigned int majorVersion>
void
CImgSoftenPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginSoften);
}

template<unsigned int majorVersion>
void
CImgSoftenPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                         ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginSoften);
}

template<unsigned int majorVersion>
ImageEffect*
CImgSoftenPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                      ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginSoften, majorVersion);
}

//
// CImgEdgeExtendPluginFactory
//
mDeclarePluginFactoryVersioned(CImgEdgeExtendPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgEdgeExtendPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeExtend);
}

template<unsigned int majorVersion>
void
CImgEdgeExtendPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                         ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeExtend);
}

template<unsigned int majorVersion>
ImageEffect*
CImgEdgeExtendPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                      ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginEdgeExtend, majorVersion);
}

//
// CImgEdgeDetectPluginFactory
//
mDeclarePluginFactoryVersioned(CImgEdgeDetectPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgEdgeDetectPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeDetect);
}

template<unsigned int majorVersion>
void
CImgEdgeDetectPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                             ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeDetect);
}

template<unsigned int majorVersion>
ImageEffect*
CImgEdgeDetectPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                          ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginEdgeDetect, majorVersion);
}

//
// CImgEdgeDetectWrapperPluginFactory
//
mDeclarePluginFactoryVersioned(CImgEdgeDetectWrapperPluginFactory, {ofxsThreadSuiteCheck();}, {});

template<unsigned int majorVersion>
void
CImgEdgeDetectWrapperPluginFactory<majorVersion>::describe(ImageEffectDescriptor& desc)
{
    return CImgBlurPlugin::describe(desc, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeDetectWrapper);
}

template<unsigned int majorVersion>
void
CImgEdgeDetectWrapperPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor& desc,
                                                                    ContextEnum context)
{
    return CImgBlurPlugin::describeInContext(desc, context, this->getMajorVersion(), this->getMinorVersion(), eBlurPluginEdgeDetectWrapper);
}

template<unsigned int majorVersion>
ImageEffect*
CImgEdgeDetectWrapperPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                                                 ContextEnum /*context*/)
{
    return new CImgBlurPlugin(handle, eBlurPluginEdgeDetectWrapper, majorVersion);
}


// Declare old versions for backward compatibility.
// They have default for processAlpha set to false
static CImgBlurPluginFactory<3> oldp1(kPluginIdentifier, kPluginVersionMinorOld);
static CImgLaplacianPluginFactory<3> oldp2(kPluginIdentifierLaplacian, kPluginVersionMinorOld);
static CImgChromaBlurPluginFactory<3> oldp3(kPluginIdentifierChromaBlur, kPluginVersionMinorOld);
static CImgBloomPluginFactory<3> oldp4(kPluginIdentifierBloom, kPluginVersionMinorOld);
mRegisterPluginFactoryInstance(oldp1)
mRegisterPluginFactoryInstance(oldp2)
mRegisterPluginFactoryInstance(oldp3)
mRegisterPluginFactoryInstance(oldp4)
// EdgeDetect version 4 is kept for backward compatibility (RMS gradient direction)
static CImgEdgeDetectPluginFactory<kPluginVersionMajor> oldp9(kPluginIdentifierEdgeDetect, kPluginVersionMinor);
mRegisterPluginFactoryInstance(oldp9)
// Blur, Laplacian, Sharpen and Soften version 4 are kept for backward compatibility (IIR Gaussian default,
// no Minimum and Maximum in Sharpen and Soften)
static CImgBlurPluginFactory<kPluginVersionMajor> old4p1(kPluginIdentifier, kPluginVersionMinor);
static CImgLaplacianPluginFactory<kPluginVersionMajor> old4p2(kPluginIdentifierLaplacian, kPluginVersionMinor);
static CImgSharpenPluginFactory<kPluginVersionMajor> old4p6(kPluginIdentifierSharpen, kPluginVersionMinor);
static CImgSoftenPluginFactory<kPluginVersionMajor> old4p7(kPluginIdentifierSoften, kPluginVersionMinor);
mRegisterPluginFactoryInstance(old4p1)
mRegisterPluginFactoryInstance(old4p2)
mRegisterPluginFactoryInstance(old4p6)
mRegisterPluginFactoryInstance(old4p7)
// ErodeBlur version 4 is kept for backward compatibility (triangle filter, its own thresholds, black outside)
static CImgErodeBlurPluginFactory<kPluginVersionMajor> old4p5(kPluginIdentifierErodeBlur, kPluginVersionMinor);
mRegisterPluginFactoryInstance(old4p5)
// ChromaBlur, Bloom and EdgeExtend version 4 are kept for backward compatibility (the raw mask weight)
static CImgChromaBlurPluginFactory<kPluginVersionMajor> old4p3(kPluginIdentifierChromaBlur, kPluginVersionMinor);
static CImgBloomPluginFactory<kPluginVersionMajor> old4p4(kPluginIdentifierBloom, kPluginVersionMinor);
static CImgEdgeExtendPluginFactory<kPluginVersionMajor> old4p8(kPluginIdentifierEdgeExtend, kPluginVersionMinorEdgeExtend);
mRegisterPluginFactoryInstance(old4p3)
mRegisterPluginFactoryInstance(old4p4)
mRegisterPluginFactoryInstance(old4p8)

static CImgBlurPluginFactory<kPluginVersionMajorFIR> p1(kPluginIdentifier, kPluginVersionMinorBlurFIR);
static CImgLaplacianPluginFactory<kPluginVersionMajorFIR> p2(kPluginIdentifierLaplacian, kPluginVersionMinorFIR);
static CImgChromaBlurPluginFactory<kPluginVersionMajorChromaBlur> p3(kPluginIdentifierChromaBlur, 0);
static CImgBloomPluginFactory<kPluginVersionMajorBloom> p4(kPluginIdentifierBloom, 0);
static CImgErodeBlurPluginFactory<kPluginVersionMajorErodeBlur> p5(kPluginIdentifierErodeBlur, 0);
static CImgSharpenPluginFactory<kPluginVersionMajorFIR> p6(kPluginIdentifierSharpen, kPluginVersionMinorFIR);
static CImgSoftenPluginFactory<kPluginVersionMajorFIR> p7(kPluginIdentifierSoften, kPluginVersionMinorFIR);
static CImgEdgeExtendPluginFactory<kPluginVersionMajorEdgeExtend> p8(kPluginIdentifierEdgeExtend, 0);
static CImgEdgeDetectPluginFactory<kPluginVersionMajorEdgeDetect> p9(kPluginIdentifierEdgeDetect, 0);
mRegisterPluginFactoryInstance(p1)
mRegisterPluginFactoryInstance(p2)
mRegisterPluginFactoryInstance(p3)
mRegisterPluginFactoryInstance(p4)
mRegisterPluginFactoryInstance(p5)
mRegisterPluginFactoryInstance(p6)
mRegisterPluginFactoryInstance(p7)
mRegisterPluginFactoryInstance(p8)
mRegisterPluginFactoryInstance(p9)
static CImgEdgeDetectWrapperPluginFactory<kPluginVersionMajorEdgeDetectWrapper> p10(kPluginIdentifierEdgeDetectWrapper, 0);
mRegisterPluginFactoryInstance(p10)

OFXS_NAMESPACE_ANONYMOUS_EXIT
