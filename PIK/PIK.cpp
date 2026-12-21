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
 * OFX PIK plugin.
 */
/*
 * TODO:
 * *Screen Matte
 * Clip Rollback: compute a mask of the non-clipped areas, dilate this mask and the values inside, then mask the result with this mask and values.
 * Screen Dilate: dilate (or erode) the matte
 * Screen Softness: blur the matte
 * Screen Despot Black: dilate followed by erode of the same amount (closing)
 * Screen Despot White: erode followed by dilate of the same amount (opening)
 */
/*
   IBK tutorials:


   Nuke doc tutorial:
   http://help.thefoundry.co.uk/nuke/content/getting_started/tutorial3/image_based_keying.html

   Video tutorial by Foundry (Basic Workflows: Image Based Keyer):
   https://www.youtube.com/watch?v=-GmMC0AYXJ4

   Advanced tutorial:
   https://compositingmentor.com/2014/07/19/advanced-keying-breakdown-alpha-1-4-ibk-stacked-technique/

 */
/*
   https://tiraoka.blogspot.com/2015/07/secret-of-ibk.html

   secret of IBK


   There are some nice tutorials about IBK in the following link,

   http://compositingmentor.com

   This is pretty much amazing! Thank you pretty much, Tony.

   IBK node which IBK Colour and IBK Gizmo have it inside themselves can be broken down into the following formula.

   alpha = (Ag-Ar*rw-Ab*gbw)<=0?1:clamp(1-(Ag-Ar*rw-Ab*gbw)/(Bg-Br*rw-Bb*gbw))

   A is pfg and B is c. and this is the the case of "Green" keying, I mean we choose "Green" on IBK.
   rw is the value of "red weight" and gbw is the value of "green/blue weight".

   So, When preparing clean plate with IBK Colour, we need to tweak the value of the "darks" and the "lights" on itself. The "darks" is the "offset" of the Grade node which affects on input plate in IBK Colour. The "lights" is the "multiple" of the Grade node as well.

   Anyway, we compare green and red + blue. If the pixel goes "green > red + blue", the pixel would be remained. Or if the pixel goes to "green < red + blue", the pixel would be turned to black. I mean IBK Colour-wise.

   When the green in the green screen looks saturated, I usually take the red or the blue value of "lights" up.
   When the green in the green screen doesn't so saturated, I usually take the red or the blue value of "lights" down. This is the case of Green screen.


   the top node(IBK Colour) of IBK Stack, this is the case of "Saturated"
   the top node(IBK Colour) of IBK Stack, this is the case of "Less Saturated"
   the clean plate which is the resulted of IBK stack.

   checking for key extract

   And "use bkg luminance" on "IBK Gizmo" works like "Additive Keyer"
   See http://www.nukepedia.com/written-tutorials/additive-keyer/
   This is also awesome great tutorial.

 */

/*
   http://www.jahshaka.com/forums/archive/index.php/t-16044.html
   http://www.jahshaka.com/forums/showthread.php?16044-Bestest-Keyer-For-Detail

   Keylight is definitely not a chroma keyer. It's a color difference keyer that uses a mix (in Shake-speak) i.e. blend i.e. dissolve operation instead of a max operation to combine the non-backing screen channels. For a green screen the math would be g-(r*c+b*(1-c)) where c controls the mix between the red and the blue channel. This approach generally gives better results for transparent objects, hair, motion blur, defocus, etc. compared to keyers which use max, but it's biggest problem is that it produces a weaker core matte. It's especially sensitive to secondary colors which contain the backing screen color (i.e. yellow and cyan for a green screen).

   IBK is a color difference keyer with a very simple basic algorithm. In case of a green screen the math is g-(r*rw+b*bw), where rw is the red weight and bw is the blue weight with a default value of 0.5 for both. What makes it sophisticated (among other things) is the way it uses another image to scale the result of the above mentioned equation.

   Every keyer scales (normalizes) the result of it's basic algorithm so that, on one end, you get 1 for the pixels that match the chosen screen color, and 0, on the other end, for the pixels that contain no or little of the primary color of the backing screen (this is afterward inverted so you end up with black for the transparent parts of the image and white for the opaque parts).

   Keylight, for example, scales the result of it's basic algorithm (which is g-(r*0.5+b*0.5), the same as IBK by default) by dividing it with the the result of gc-(rc*0.5+bc*0.5), where rc,gc and gc are the red, green and blue values of the chosen screen color. IBK does the same if you set "pick" as the screen type and select the backing screen color. If you set screen type to "C-green" or "C-blue" instead of using a single value for normalizing the result of the basic equation (i.e. the unscaled matte image), it processes a "control" image with the gc-(rc*rw+bc*bw) formula pixel by pixel, and then divides the unscaled matte image with the processed control image.
 */
/*
   about keying in general:
   https://bradwoodgate.files.wordpress.com/2011/06/i7824248innovations.pdf

   how to shoot a good keyable greenscreen:
   http://vfxio.com/PDFs/Screaming_at_the_Greenscreen.pdf
 */

#include <array>
#include <cmath>
#include <cfloat> // DBL_MAX, FLT_MAX
#include <limits>
#include <algorithm>

#include "ofxsProcessing.H"
#include "ofxsCopier.h" // fillBlack
#include "ofxsMacros.h"
#include "ofxsMaskMix.h"
#include "ofxsLut.h"
#include "ofxsCoords.h"
#include "ofxsNonFinite.h" // clampToFloatRange, finiteSample
#include "KeyerUtils.h"


using namespace OFX;

OFXS_NAMESPACE_ANONYMOUS_ENTER

#define kPluginName "PIK"
#define kPluginGrouping "Keyer"
#define kPluginDescription \
    "A keyer that works by generating a clean plate from the green/blue screen sequences. Inspired by Paul Lambert's IBK and Pieter Van Houte's KAK (for Fusion) keyers.\n" \
    "\n" \
    "PIK needs the color of the screen at each pixel, and it gets it in one of two ways: from the C input, usually a clean plate that PIKColor builds from the foreground, or from a single color picked on the screen (Screen Type: Pick).\n" \
    "\n" \
    "The blue- or greenscreen image should be used as the Fg input, which is used to compute the output color. If that image contains significant noise, a denoised version should be used as the PFg input, which is used to pull the key. The C input should either be a clean plate or the output of PIKColor, and is used as the screen color if the 'Screen Type' is not 'Pick'. The Bg image shows through the semi-transparent edges when 'Use Bg Luminance' or 'Use Bg Chroma' is checked, and the Composite output is composited over it. Optionally, an inside mask (a.k.a. holdout matte or core matte) and an outside mask (a.k.a. garbage matte) can be connected to inputs InM and OutM. Note that the outside mask takes precedence over the inside mask.\n" \
    "\n" \
    "If PIKColor is used to build the clean plate, the PIKColor Source input should be the same as the PFg input to PIK, e.g. the denoised footage, and the inside mask of PIK can also be fed into the InM input of PIKColor.\n" \
    "\n" \
    "Red Weight and Blue/Green Weight set how much the two other channels count against the screen channel, and so how hard the matte is. If, after Screen Subtraction, an edge keeps a slight tint of the screen color, the screen was not fully removed there because the matte is too dense at that edge: it is not spill. Lower the weight of the channel that dominates the edge (Red Weight for a reddish edge). The weights act on the whole image, so an edge that needs other weights is best keyed by a second PIK, the two results being combined with a KeyMix.\n" \
    "\n" \
    "The Alpha Bias setting may be used either if there is a strong global color cast on the scene (e.g. the green or blue screen color is not pure), or if parts of the foreground are transparent in the output. This color is considered by the algorithm as being a grey reference: all colors from the PFg input are first normalized by this color before computation.\n" \
    "If the Alpha Bias is set, but the screen subtraction has a strong color bias (e.g. the despilled areas show the screen color), uncheck 'Use Alpha Bias for Despill' and set the Despill Bias to the color of the foreground elements that are most affected by the color bias.\n" \
    "\n" \
    "'Luminance Match' recovers the semi-transparent parts of the foreground that are brighter than the screen: where the PFg color used for the matte is brighter than the screen color, it is scaled down to the luminance of the screen color. Lowering the Screen Range divides the PFg color by it (up to the luminance of the screen color), which cleans up the noise in the screen areas, but a value that is too low also makes dark parts of the foreground transparent. A screen range of 0 or less makes the matte opaque, without screen subtraction. 'Luminance Level' (with its Enable) makes the overall effect stronger or weaker: in both luminances, the excess of the screen channel over the larger of the two other channels (up to 1) is weighted by the luminance level instead of its luminance coefficient. With a positive screen range, Luminance Match only changes the alpha: the screen subtraction uses the matte without it.\n" \
    "\n" \
    "'Autolevels' softens the hard edges of strongly saturated foreground colors: before the matte is computed, the larger of the two other channels (red and green for a blue screen, red and blue for a green screen) is lowered to the smaller one in the PFg color used for the matte, and neither is left above the screen channel unless an override keeps it. The weights could soften those edges too, but they change the whole image, whereas Autolevels changes only the saturated colors. With Autolevels on, the weights no longer behave as described above, so it is best used in a PIK of its own, whose result is combined with the other PIKs through a KeyMix.\n" \
    "The Yellow, Cyan and Magenta overrides limit Autolevels for those hues: on a blue screen, Magenta keeps red and Cyan keeps green, up to blue; on a green screen, Cyan keeps blue up to green, and Yellow sets red to the mean of red and green where red is above green. Autolevels changes only the copy of the PFg color used to pull the matte: the output color changes only through that matte (its alpha and the screen subtraction). For example, a saturated red subject in front of a blue screen gets a magenta fringe, which Autolevels removes; but Autolevels also lowers the red of a magenta object, which then looks like the screen to the key and becomes partly transparent, unless Magenta is checked.\n" \
    "\n" \
    "'RGBA Legal' raises the alpha to the luminance of the screen-subtracted color where it is lower, so that the output is not brighter than its alpha.\n" \
    "\n" \
    "'Screen Subtraction' (a.k.a. despill) removes the background color from the output via a subtraction process (1-alpha times the screen color is subtracted at each pixel). When unchecked, the output is simply the original Fg premultiplied with the generated matte.\n" \
    "\n" \
    "'Use Bg Luminance' and 'Use Bg Chroma' let the new background show through the semi-transparent edges: the luminance of the output is scaled by that of Bg, and its chromaticity is mixed with that of Bg, both by 1 - alpha. They can also hide a fringe that some screens leave along the edges, where one channel of the screen is darker or lighter: make the Bg input brighter or darker (with a Grade just before PIK, or only inside a roto shape around the fringe) until the fringe disappears.\n" \
    "\n" \
    "The output of PIK is controlled by the \"Output Mode\" option. For example, if the output is \"Premultiplied\", it should be composited with the background using a Merge-over operation.\n" \
    "\n" \
    "The basic equation used to extract the key in PIK is (in the case of \"green\" keying):\n" \
    "alpha = 1 if Bg, (Ag-Ar*rw-Ab*gbw) or (Bg-Br*rw-Bb*gbw) is zero or negative, else 1-(Ag-Ar*rw-Ab*gbw)/(Bg-Br*rw-Bb*gbw)\n" \
    "A is input PFg and B is input C, rw is the value of \"Red Weight\" and gbw is the value of \"Blue/Green Weight\". Since version 2, negative components of B count as 0 in its key (Br, Bb), but not in the screen subtraction.\n" \
    "\n" \
    "See also: https://compositingmentor.com/2014/07/19/advanced-keying-breakdown-alpha-1-4-ibk-stacked-technique/"

#define kPluginIdentifier "net.sf.openfx.PIK"
// version 1.0: initial version
// version 1.1: a soft replace color with (almost) zero luminance is replaced by white, as black is (instead of NaN)
// version 2.0: the Colorspace parameter also applies to the normalization of the Soft Color screen and inside
//              replace colors (with a Rec. 709 fallback for colors with a tiny or negative luminance, e.g. bluish
//              colors in ACES AP0) and to the conversion of Bg for "Use Bg Luminance/Chroma". Version 1 always used
//              Rec. 709 there, whatever the Colorspace, and is kept (deprecated) so that old projects render the same.
// versions 1.1 and 2.0: in the filter context, the Fg input is the Source clip (labelled Fg), as the OpenFX spec
//              mandates (the filter context had no Source clip, so hosts failed, e.g. HostSupport's default RoD;
//              issue #165); the general context still has the Fg clip, so existing projects are unchanged.
//              In the filter context, Source is RGBA and the Output components are those of Source, as
//              the spec mandates (issue #190; the Output was forced to RGBA). With an RGB Fg (general
//              context), "Add to Inside Mask" source alpha treats it as opaque (it read the next
//              pixel's red as alpha).
// versions 1.1 and 2.0: non-finite input samples give a finite output (issue #213): a NaN sample is
//              keyed as 0, +-inf as +-FLT_MAX (a NaN gave a NaN alpha, which the Clamp option let
//              through, and an infinite one gave inf - inf); with Clamp, the matte is in [0,1]. Sums
//              and products that may overflow are clamped to the float range; when a colour
//              conversion could overflow, its inputs are bounded to FLT_MAX/2 (FLT_MAX/8 in XYZ),
//              and when the luminance of the biases overflows, they are bounded to FLT_MAX/2; the
//              weights are kept in [-1.3e269,1.3e269], and the colour parameters in the float
//              range. A NaN Pick colour component is 0 (it picked Blue). The output for finite
//              inputs is unchanged where its computation did not overflow.
// versions 1.1 and 2.0: the opaque alpha of the Source and Clean Plate outputs of an RGB input, and of the
//              Source Alpha, Inside Mask and Outside Mask outputs, is 1 in 16-bit images too (it was 1/65535)
// versions 1.1 and 2.0: the Composite output is over Bg (it was over opaque black unless Use Bg Luminance or
//              Use Bg Chroma was checked: Bg was not read)
// versions 1.1 and 2.0: where C has no sample (outside its region of definition), the screen colour is
//              transparent black, so the matte is opaque there (the screen colour of the previous pixel read
//              was kept, which depended on the tiling and the threads)
// versions 1.1 and 2.0: the Composite output covers the regions of definition of both Fg and Bg (it was
//              cropped to Fg's), it is Bg where Fg has no sample, and Bg is transparent where it has no
//              sample (it was opaque black)
// versions 1.1 and 2.0: Clean Plate output with C disconnected (and a screen type other than Pick) is not a
//              pass-through of the disconnected C (which 1.0, in Natron 2.5, was): it is transparent black (issue #328)
// versions 1.1 and 2.0: without Screen Subtraction, Fg is premultiplied by the matte before the screen matte
//              clip and the masks (it was premultiplied after them), so that where the clip or the outside
//              mask lowers the matte from a to a', the colour is Fg * a' (it was Fg * a'^2 / a), and the
//              Screen and Inside Replace colours are added to the premultiplied colour, as with Screen
//              Subtraction (they were multiplied by the matte too) (issue #633)
// versions 1.1 and 2.0: where Clip Black raises a negative matte (Clamp off) to 0, the Screen Replace colour is
//              not added (the whole raise got the replace colour, so the pixel had a colour at alpha 0)
//              (issue #654)
// version 2.0: Luminance Match (with Screen Range), Autolevels (with the Yellow, Cyan and Magenta overrides) and
//              RGBA Legal are implemented (issue #281); RGBA Legal is on by default, as in the IBKGizmo keyer, so
//              that the alpha is at least the luminance of the screen-subtracted color (the alpha was 0 in
//              saturated screen-like colors). Unreleased, then fixed in place: the Luminance Level (with its
//              Enable) is implemented, the Screen Range scales the screen color in the luminance match, a
//              Screen Range of 0 or less gives an opaque matte without screen subtraction (it used the
//              limit), Autolevels also limits the two other channels to the screen channel, and negative
//              screen color components count as 0 in the screen key (not in the despill).
//              Version 1 keeps them all hidden and off.
// version 2.0: the masks combine with the matte as coverages: the outside mask m multiplies the matte and the
//              colour by 1 - m (version 1 lowered the matte to 1 - m where it was above), and the inside mask
//              gives the matte alpha + m - alpha m, the colour blending by m towards the pixel made opaque
//              with the Inside Replace method (version 1 raised the matte to m where it was below, and added
//              the replace colour for the raise); "Add to Inside Mask" combines the Fg alpha with the inside
//              mask the same way (version 1 used the larger of the two). The Source replace method puts back,
//              where the matte is raised from alpha by d, the fraction d / (1 - alpha) of the colour that the
//              screen subtraction (or, without Screen Subtraction, the premultiplication) removed, so that a
//              matte raised to 1 gives the Fg colour (version 1 added d times the Fg colour). Version 1 keeps
//              its rules (issue #655).
#define kPluginVersionMajor 2 // Incrementing this number means that you have broken backwards compatibility of the plug-in.
#define kPluginVersionMinor 0 // Increment this when you have fixed a bug or made it faster.

// a Soft Color replace color is normalized to unit luminance. Below this luminance (in absolute
// value), it is replaced by white, as black is. Real replace colors are far above it; it is also
// well above the rounding error of the luminance of a zero-luminance color (exactly 0 without FMA,
// about 1e-9 with FMA contraction, e.g. on arm64).
#define kReplaceColorLuminanceMin 1e-6

#define kSupportsTiles 1
#define kSupportsMultiResolution 1
#define kSupportsRenderScale 1
#define kSupportsMultipleClipPARs false
#define kSupportsMultipleClipDepths false
#define kRenderThreadSafety eRenderFullySafe

#define kClipFg "Fg"
#define kClipFgHint "The blue- or greenscreen image. Used to compute the output color."
#define kClipPFg "PFg"
#define kClipPFgHint "(optional) The preprocessed/denoised blue- or greenscreen image. Used to compute the output key (alpha). A denoised image usually gives a less noisy key. If not connected, the Fg input is used instead."
#define kClipC "C"
#define kClipCHint "(optional) A clean plate if available, or the output of PIKColor to generate the clean plate at each frame."
#define kClipBg "Bg"
#define kClipBgHint "(optional) The new background. With 'Use Bg Luminance' or 'Use Bg Chroma', its luminance or its chromaticity shows through the semi-transparent edges, and the Composite output is composited over it."
#define kClipInsideMask "InM"
#define kClipInsideMaskHintStart "Inside mask (holdout or core matte), read from its alpha: where it is 1, the pixel is kept as opaque foreground."
#define kClipInsideMaskHint kClipInsideMaskHintStart " Where the mask is m, the matte is raised to m where it is lower."
#define kClipInsideMaskHintV2 kClipInsideMaskHintStart " Where the mask is m, the matte becomes alpha + m - alpha*m (the union of the two coverages), and the color is blended by m towards the opaque foreground given by the Inside Replace method."
#define kClipOutsidemask "OutM"
#define kClipOutsideMaskHintStart "Outside mask (garbage matte), read from its alpha: where it is 1, the pixel is made transparent background, which cuts out rigs, markers and anything else that is not part of the subject. Where both masks are 1, the Outside Mask wins."
#define kClipOutsideMaskHint kClipOutsideMaskHintStart " Where the mask is m, the matte is lowered to 1 - m where it is higher."
#define kClipOutsideMaskHintV2 kClipOutsideMaskHintStart " Where the mask is m, the matte and the color are multiplied by 1 - m."

#define kParamScreenType "screenType"
#define kParamScreenTypeLabel "Screen Type"
#define kParamScreenTypeHint "The type of background screen used for the key."
#define kParamScreenTypeOptionGreen "C-Green", "Background screen with a green tint.", "green"
#define kParamScreenTypeOptionBlue "C-Blue", "Background screen with a blue tint.", "blue"
#define kParamScreenTypeOptionPick "Pick", "The background screen color is selected by the \"color\" parameter, and the type of screen (green or blue) is set automatically from this color.", "pick"
enum ScreenTypeEnum
{
    eScreenTypeGreen = 0,
    eScreenTypeBlue,
    eScreenTypePick,
};

#define kParamScreenTypeDefault eScreenTypeBlue

#define kParamColor "color"
#define kParamColorLabel "Color"
#define kParamColorHint "The screen color in case 'Pick' was chosen as the 'Screen Type'."

#define kParamRedWeight "redWeight"
#define kParamRedWeightLabel "Red Weight"
#define kParamRedWeightHint "Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation."
#define kParamRedWeightDefault 0.5 // 1 in IBK, 0.5 in IBKGizmo

#define kParamBlueGreenWeight "blueGreenWeight"
#define kParamBlueGreenWeightLabel "Blue/Green Weight"
#define kParamBlueGreenWeightHint "Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation."
#define kParamBlueGreenWeightDefault 0.5 // 0 in IBK, 0.5 in IBKGizmo

#define kParamAlphaBias "alphaBias"
#define kParamAlphaBiasLabel "Alpha Bias"
#define kParamAlphaBiasHint "Divide C and PFg colors by this color before computing alpha. This may be used when the whole scene, including the background, has a strong color cast."

#define kParamDespillBias "despillBias"
#define kParamDespillBiasLabel "Despill Bias"
#define kParamDespillBiasHint "Divide C color by this color before despill."

#define kParamDespillBiasIsAlphaBias "despillBiasIsAlphaBias"
#define kParamDespillBiasIsAlphaBiasLabel "Use Alpha Bias for Despill"
#define kParamDespillBiasIsAlphaBiasHint "Use alpha bias color for despill instead of despill bias color."

#define kParamLMEnable "lmEnable"
#define kParamLMEnableLabel "Luminance Match Enable"
#define kParamLMEnableHint "Takes the luminance into account in the key: where the PFg color is brighter than the screen color, it is scaled down to the luminance of the screen color before the matte is computed. Only the alpha is changed."
#define kParamLMEnableDefault false

#define kParamLevel "level"
#define kParamLevelLabel "Screen Range"
#define kParamLevelHint "Helps retain blacks and shadows: the PFg color is divided by the screen range before the luminance match (up to the luminance of the screen color). A screen range of 0 or less makes the matte opaque, without screen subtraction."
#define kParamLevelDefault 1

#define kParamLuma "luma"
#define kParamLumaLabel "Luminance Level"
#define kParamLumaHint "Makes the luminance match stronger or weaker: in the luminances of the PFg color and of the screen color, the excess of the screen channel over the larger of the two other channels (up to 1) is weighted by this level instead of its luminance coefficient (0.0722 for blue and 0.7152 for green in Rec. 709). At that coefficient, the luminance match is unchanged; a lower level gives a more opaque matte where the PFg color is brighter than the screen color, a higher one a more transparent matte. Only used if its Enable is checked."
#define kParamLumaDefault 0

#define kParamLLEnable "llEnable"
#define kParamLLEnableLabel "Enable"
#define kParamLLEnableHint "Enables the Luminance Level."
#define kParamLLEnableDefault false

#define kParamAutolevels "autolevels"
#define kParamAutolevelsLabel "Autolevels"
#define kParamAutolevelsHint "Removes hard edges from the matte: in the PFg color used for the matte, the larger of the two other channels (red and green for a blue screen, red and blue for a green screen) is lowered to the smaller one, and neither is left above the screen channel unless an override keeps it."
#define kParamAutolevelsDefault false

#define kParamYellow "yellow"
#define kParamYellowLabel "Yellow"
#define kParamYellowHint "Override autolevel with yellow component."
#define kParamYellowDefault false

#define kParamCyan "cyan"
#define kParamCyanLabel "Cyan"
#define kParamCyanHint "Override autolevel with cyan component."
#define kParamCyanDefault false

#define kParamMagenta "magenta"
#define kParamMagentaLabel "Magenta"
#define kParamMagentaHint "Override autolevel with magenta component."
#define kParamMagentaDefault false

#define kGroupScreenMatte "screenMatte"
#define kGroupScreenMatteLabel "Screen Matte"

#define kParamScreenClipMin "screenClipMin"
#define kParamScreenClipMinLabel "Clip Black"
#define kParamScreenClipMinHint "Any alpha below this value is set to 0."

#define kParamScreenClipMax "screenClipMax"
#define kParamScreenClipMaxLabel "Clip White"
#define kParamScreenClipMaxHint "Any alpha above this value is set to 1."

#define kParamScreenReplace "screenReplace"
#define kParamScreenReplaceLabel "Screen Replace"
#define kParamScreenReplaceHint "What to do with the color of the pixels for which alpha was modified by the screen matte settings."

#define kParamScreenReplaceColor "screenReplaceColor"
#define kParamScreenReplaceColorLabel "Screen Replace Color"
#define kParamScreenReplaceColorHint "The color to use when the Screen Replace parameter is set to Soft or Hard Color."

#define kParamSS "ss"
#define kParamSSLabel "Screen Subtraction"
#define kParamSSHint "Checked: the screen color is subtracted from the foreground (despill). Unchecked: the foreground is only premultiplied by the matte."
#define kParamSSDefault true

#define kParamClampAlpha "clampAlpha"
#define kParamClampAlphaLabel "Clamp"
#define kParamClampAlphaHint "Clamp matte to 0-1."
#define kParamClampAlphaDefault true

#define kParamRGBAL "rgbal"
#define kParamRGBALLabel "RGBA Legal"
#define kParamRGBALHint "Legalize rgba relationship: the alpha is at least the luminance of the screen-subtracted color."
#define kParamRGBALDefault true // false in IBK, true in IBKGizmo

#define kGroupInsideMask "insideMask"
#define kGroupInsideMaskLabel "Inside Mask"

#define kParamSourceAlpha "sourceAlphaHandling"
#define kParamSourceAlphaLabel "Source Alpha"
#define kParamSourceAlphaHint \
    "How the alpha embedded in the Source input should be used"
#define kParamSourceAlphaOptionIgnore "Ignore", "Ignore the source alpha.", "ignore"
#define kParamSourceAlphaOptionAddToInsideMask "Add to Inside Mask", "The Source alpha counts as part of the inside mask. Use for multi-pass keying.", "inside"
#define kParamSourceAlphaOptionAddToInsideMaskV2 "Add to Inside Mask", "The Source alpha counts as part of the inside mask, as the union of the two coverages (mask + alpha - mask*alpha). Use for multi-pass keying.", "inside"
//#define kParamSourceAlphaOptionNormal "Normal", "Foreground key is multiplied by source alpha when compositing.", "normal"
enum SourceAlphaEnum
{
    eSourceAlphaIgnore,
    eSourceAlphaAddToInsideMask,
    //eSourceAlphaNormal,
};

#define kParamInsideReplace "insideReplace"
#define kParamInsideReplaceLabel "Inside Replace"
#define kParamInsideReplaceHint "What to do with the color of the pixels for which alpha was modified by the inside mask."
#define kParamReplaceOptionNone "None", "Subtracted image is not affected by alpha modifications.", "none"
#define kParamReplaceOptionSource "Source", "Where the alpha is changed, the Fg color is added in proportion to the change.", "source"
#define kParamReplaceOptionSourceV2 "Source", "When alpha is raised, a corresponding part of the color removed by the screen subtraction (or by the premultiplication, without Screen Subtraction) is put back: raising alpha to 1 gives the Fg color.", "source"
#define kParamReplaceOptionHardColor "Hard Color", "Where the alpha is changed, the replace color is added in proportion to the change.", "hardcolor"
#define kParamReplaceOptionSoftColor "Soft Color", "Where the alpha is changed, the replace color is added in proportion to the change, with its luminance matched to that of Fg.", "softcolor"
enum ReplaceEnum
{
    eReplaceNone,
    eReplaceSource,
    eReplaceHardColor,
    eReplaceSoftColor,
};

#define kParamInsideReplaceColor "insideReplaceColor"
#define kParamInsideReplaceColorLabel "Inside Replace Color"
#define kParamInsideReplaceColorHint "The color to use when the Inside Replace parameter is set to Soft or Hard Color."

#define kParamNoKey "noKey"
#define kParamNoKeyLabel "No Key"
#define kParamNoKeyHint "Apply despill, background luminance and chroma to Fg rgba input using the Fg alpha channel as the key - no key is pulled, but Inside Mask and Outside Mask are applied if connected."
#define kParamNoKeyDefault false

#define kParamUBL "ubl"
#define kParamUBLLabel "Use Bg Luminance"
#define kParamUBLHint "Where the matte is semi-transparent, scale the luminance of the output by that of Bg (weighted by 1 - alpha), so that the new background shows through the edges. Luminance is computed using the given Colorspace." // only applied where the key is transparent
#define kParamUBLDefault false

#define kParamUBC "ubc"
#define kParamUBCLabel "Use Bg Chroma"
#define kParamUBCHint "Where the matte is semi-transparent and Bg is not black, mix the chromaticity of the output with that of Bg (by 1 - alpha). Chroma is computed using the given Colorspace."
#define kParamUBCDefault false

#define kParamColorspace "colorspace"
#define kParamColorspaceLabel "Colorspace"
#define kParamColorspaceHint "Formula used to compute luminance and chrominance from RGB values: the luminance of the Soft Color replace colors and the Fg luminance they are matched to, and the luminance and chrominance of the output and of Bg for the \"Use Bg Luminance\" and \"Use Bg Chroma\" options."
#define kParamColorspaceHintV1 "Formula used to compute luminance and chrominance from RGB values: the Fg luminance that the Soft Color replace colors are matched to, and the luminance and chrominance of the output for the \"Use Bg Luminance\" and \"Use Bg Chroma\" options. In this version (1.x) of the plug-in, the luminance of the Soft Color replace colors and the luminance and chrominance of Bg always use Rec. 709, whatever the Colorspace: use version 2 for the Colorspace to apply to them too."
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

#define kParamOutputMode "show"
#define kParamOutputModeLabel "Output Mode"
#define kParamOutputModeHint \
    "What image to output. The Source output, and the Clean Plate output with C connected (and a Screen Type other " \
    "than Pick), are pass-throughs of their input: a host that uses this shortcut outputs the input unchanged, so " \
    "its NaN and infinite samples stay as they are, and an RGB input gets the alpha that the host gives it. When " \
    "PIK renders these outputs itself, it replaces those samples with finite ones and makes an RGB input opaque."
#define kParamOutputModeOptionSource "Source", "The PFg input (or Fg input, if PFg is not connected).", "source"
#define kParamOutputModeOptionSourceAlpha "Source Alpha", "The Alpha channel from the PFg input (or Fg input, if PFg is not connected), displayed as luminance.", "sourcealpha"
#define kParamOutputModeOptionCleanPlate "Clean Plate", "The clean plate from the C input; if C is not connected, the screen color with the Pick screen type, else transparent black.", "cleanplate"
#define kParamOutputModeOptionScreenMatte "Screen Matte", "The screen matte after keying and screen matte processing, but before applying the inside and outside mask, displayed as luminance.", "screenmatte"
#define kParamOutputModeOptionInsideMask "Inside Mask", "The inside mask, displayed as luminance.", "insidemask"
#define kParamOutputModeOptionOutsideMask "Outside Mask", "The outside mask, displayed as luminance.", "outsidemask"
#define kParamOutputModeOptionCombinedMatte "Combined Matte", "The final matte, after applying inside and outside mask, displayed as luminance.", "matte"
#define kParamOutputModeOptionStatus "Status", "An image showing which pixels are pure background (black), pure foreground (white), partially transparent (grey), affected by Screen Replace (green), affected by Inside Replace (blue), or affected by Outside Mask (red).", "status"
#define kParamOutputModeOptionIntermediate "Intermediate", "Color is the source color. Alpha is the foreground key. Use for multi-pass keying.", "intermediate"
#define kParamOutputModeOptionPremultiplied "Premultiplied", "Color is the Source color after key color suppression, multiplied by alpha. Alpha is the foreground key.", "premultiplied"
#define kParamOutputModeOptionUnpremultiplied "Unpremultiplied", "Color is the Source color after key color suppression. Alpha is the foreground key.", "unpremultiplied"
#define kParamOutputModeOptionComposite "Composite", "Color is the composite of Source over Bg. Alpha is the alpha of that composite: the foreground key over the Bg alpha (opaque if Bg has no alpha, transparent where Bg has no pixel). The output covers both Source and Bg: where Source has no pixel, it is Bg.", "composite"

enum OutputModeEnum
{
    eOutputModeSource,
    eOutputModeSourceAlpha,
    eOutputModeCleanPlate,
    eOutputModeScreenMatte,
    eOutputModeInsideMask,
    eOutputModeOutsideMask,
    eOutputModeCombinedMatte,
    eOutputModeStatus,
    eOutputModeIntermediate,
    eOutputModePremultiplied,
    eOutputModeUnpremultiplied,
    eOutputModeComposite,
};

// NaN rule (issue #213): see ofxsNonFinite.h.
// The colour conversions of ofxsLut.h (luminance, RGB to XYZ and back) are linear, and are
// computed as before unless the float computation could overflow (giving inf, or inf - inf = NaN):
// the sum of the absolute values of the terms of each row bounds its partial sums. Only then are
// the inputs bounded to kRGBConversionMax (RGB to XYZ, luminance) or kXYZConversionMax (XYZ to
// RGB), where the sums of the absolute values of the coefficients of each row (below 2 and 8)
// make an overflow impossible, and the double results are in the float range.
#define kRGBConversionMax (FLT_MAX / 2)
#define kXYZConversionMax (FLT_MAX / 8)
// the bound of these sums below which the float computation can't overflow (with a margin for the
// float rounding of each operation)
#define kConversionSafeMax (FLT_MAX * (1. - 1e-6))
// the weights are in [-kWeightMax,kWeightMax], so that the keys computed in double from samples in
// the float range (three terms, each below DBL_MAX/4) are finite
#define kWeightMax ( DBL_MAX / (4. * FLT_MAX) )

// clamp to [-m,m], NaN gives 0
template<typename T>
static inline T
clampToMagnitude(T v,
                 T m)
{
    return (v > -m) ? ( (v < m) ? v : m ) : ( (v < 0) ? -m : T(0) );
}

// the absolute values of the coefficients of a linear colour conversion (row i, column j),
// from its double version applied to the unit vectors
template<void (*convert)(double, double, double, double*, double*, double*)>
static void
absCoefficients(double m[3][3])
{
    for (int j = 0; j < 3; ++j) {
        double e[3] = {0., 0., 0.};
        double o[3];
        e[j] = 1.;
        convert(e[0], e[1], e[2], &o[0], &o[1], &o[2]);
        for (int i = 0; i < 3; ++i) {
            m[i][j] = std::abs(o[i]);
        }
    }
}

// true if the float computation of a linear conversion with these absolute coefficients can't
// overflow for v (finite)
static inline bool
conversionCantOverflow(const double m[3][3],
                       const float v[3])
{
    for (int i = 0; i < 3; ++i) {
        if ( !( m[i][0] * std::abs(v[0]) + m[i][1] * std::abs(v[1]) + m[i][2] * std::abs(v[2]) < kConversionSafeMax ) ) {
            return false;
        }
    }

    return true;
}

// v, or v bounded to [-m,m] if the conversion could overflow
static inline void
conversionInput(const double coefs[3][3],
                const float v[3],
                float m,
                float out[3])
{
    const bool asIs = conversionCantOverflow(coefs, v);
    for (int i = 0; i < 3; ++i) {
        out[i] = asIs ? v[i] : clampToMagnitude(v[i], m);
    }
}

static void
rgbToXYZ(ColorspaceEnum colorspace, double m[3][3])
{
    switch (colorspace) {
    case eColorspaceRec709:
    default:
        absCoefficients<Color::rgb709_to_xyz<double> >(m);
        break;
    case eColorspaceRec2020:
        absCoefficients<Color::rgb2020_to_xyz<double> >(m);
        break;
    case eColorspaceACESAP0:
        absCoefficients<Color::rgbACESAP0_to_xyz<double> >(m);
        break;
    case eColorspaceACESAP1:
        absCoefficients<Color::rgbACESAP1_to_xyz<double> >(m);
        break;
    }
}

static void
xyzToRGB(ColorspaceEnum colorspace, double m[3][3])
{
    switch (colorspace) {
    case eColorspaceRec709:
    default:
        absCoefficients<Color::xyz_to_rgb709<double> >(m);
        break;
    case eColorspaceRec2020:
        absCoefficients<Color::xyz_to_rgb2020<double> >(m);
        break;
    case eColorspaceACESAP0:
        absCoefficients<Color::xyz_to_rgbACESAP0<double> >(m);
        break;
    case eColorspaceACESAP1:
        absCoefficients<Color::xyz_to_rgbACESAP1<double> >(m);
        break;
    }
}

static float
luminance(ColorspaceEnum colorspace,
          float const rgb[3])
{
    switch (colorspace) {
    case eColorspaceRec709:
    default:

        return Color::rgb709_to_y(rgb[0], rgb[1], rgb[2]);
        break;

    case eColorspaceRec2020:

        return Color::rgb2020_to_y(rgb[0], rgb[1], rgb[2]);
        break;

    case eColorspaceACESAP0:

        return Color::rgbACESAP0_to_y(rgb[0], rgb[1], rgb[2]);
        break;

    case eColorspaceACESAP1:

        return Color::rgbACESAP1_to_y(rgb[0], rgb[1], rgb[2]);
        break;
    }
}

// the luminance of rgb (finite), with its inputs bounded if the computation could overflow. The Y
// row of the RGB to XYZ conversion (rgbToXYZ) gives the coefficients of the luminance.
static float
luminanceFinite(ColorspaceEnum colorspace,
                const double rgbToXYZAbs[3][3],
                float const rgb[3])
{
    const double s = rgbToXYZAbs[1][0] * std::abs(rgb[0]) + rgbToXYZAbs[1][1] * std::abs(rgb[1]) + rgbToXYZAbs[1][2] * std::abs(rgb[2]);
    if (s < kConversionSafeMax) {
        return luminance(colorspace, rgb);
    }
    const float bounded[3] = {
        clampToMagnitude(rgb[0], kRGBConversionMax),
        clampToMagnitude(rgb[1], kRGBConversionMax),
        clampToMagnitude(rgb[2], kRGBConversionMax)
    };

    return luminance(colorspace, bounded);
}

class PIKProcessorBase
    : public ImageProcessor
{
protected:
    const Image *_fgImg;
    const Image *_pfgImg;
    const Image *_cImg;
    const Image *_bgImg;
    const Image *_inMaskImg;
    const Image *_outMaskImg;
    ScreenTypeEnum _screenType; // Screen Type: The type of background screen used for the key.
    float _color[3];
    bool _useColor;
    double _redWeight; // Red Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
    double _blueGreenWeight; // Blue/Green Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
    float _alphaBias[3];
    float _despillBias[3];
    bool _lmEnable; // Luminance Match Enable: Adds a luminance factor to the color difference algorithm.
    double _level; // Screen Range: Helps retain blacks and shadows.
    double _luma; // Luminance Level: the weight of the screen excess in the Luminance Match luminances.
    bool _llEnable; // Luminance Level Enable: Enables the Luminance Level.
    bool _autolevels; // Autolevels: Removes hard edges from the matte.
    bool _yellow; // Yellow: Override autolevel with yellow component.
    bool _cyan; // Cyan: Override autolevel with cyan component.
    bool _magenta; // Magenta: Override autolevel with magenta component.
    bool _ss; // Screen Subtraction: Have the keyer subtract the foreground or just premult.
    bool _clampAlpha; // Clamp: Clamp matte to 0-1.
    bool _rgbal = false; // RGBA Legal: the alpha is at least the luminance of the screen-subtracted color.
    bool _positiveScreenKey = false; // the screen key ignores negative screen color components (version 2)
    bool _coverageMasks = false; // the masks combine as coverages, Source restores the removed colour (version 2)
    double _screenClipMin;
    double _screenClipMax;
    ReplaceEnum _screenReplace;
    float _screenReplaceColor[3];
    SourceAlphaEnum _sourceAlpha;
    ReplaceEnum _insideReplace;
    float _insideReplaceColor[3];
    bool _noKey; // No Key: Apply background luminance and chroma to Fg rgba input - no key is pulled.
    bool _ubl; // Use Bg Lum: Have the output rgb be biased by the bg luminance.
    bool _ubc; // Use Bg Chroma: Have the output rgb be biased by the bg chroma.
    ColorspaceEnum _colorspace;
    OutputModeEnum _outputMode;
    bool _legacyColorspace; // PIK 1.x: Rec. 709 for the Soft Color replace colors and the Bg conversion
    // the absolute values of the coefficients of the colour conversions (see conversionCantOverflow)
    double _toXYZAbs[3][3];
    double _bgToXYZAbs[3][3];
    double _screenCoefficient = 0.; // the luminance coefficient of the screen channel (setValues)
    double _toRGBAbs[3][3];

public:

    PIKProcessorBase(ImageEffect &instance)
        : ImageProcessor(instance)
        , _fgImg(NULL)
        , _pfgImg(NULL)
        , _cImg(NULL)
        , _bgImg(NULL)
        , _inMaskImg(NULL)
        , _outMaskImg(NULL)
        , _screenType(kParamScreenTypeDefault)
        , _useColor(false)
        , _redWeight(kParamRedWeightDefault)
        , _blueGreenWeight(kParamBlueGreenWeightDefault)
        , _lmEnable(kParamLMEnableDefault)
        , _level(kParamLevelDefault)
        , _luma(kParamLumaDefault)
        , _llEnable(kParamLLEnableDefault)
        , _autolevels(kParamAutolevelsDefault)
        , _yellow(kParamYellowDefault)
        , _cyan(kParamCyanDefault)
        , _magenta(kParamMagentaDefault)
        , _ss(kParamSSDefault)
        , _clampAlpha(kParamClampAlphaDefault)
        , _screenClipMin(0.)
        , _screenClipMax(1.)
        , _screenReplace(eReplaceSoftColor)
        , _sourceAlpha(eSourceAlphaIgnore)
        , _insideReplace(eReplaceSoftColor)
        , _noKey(kParamNoKeyDefault)
        , _ubl(kParamUBLDefault)
        , _ubc(kParamUBCDefault)
        , _colorspace(eColorspaceRec709)
        , _outputMode(eOutputModePremultiplied)
        , _legacyColorspace(false)
    {
        _color[0] = _color[1] = _color[2] = 0.;
        _alphaBias[0] = _alphaBias[1] = _alphaBias[2] = 0.;
        _despillBias[0] = _despillBias[1] = _despillBias[2] = 0.;
        _screenReplaceColor[0] = _screenReplaceColor[1] = _screenReplaceColor[2] = 0.;
        _insideReplaceColor[0] = _insideReplaceColor[1] = _insideReplaceColor[2] = 0.;
    }

    // RGBA Legal (a setter rather than one more positional argument of setValues())
    void setRGBALegal(bool rgbal) { _rgbal = rgbal; }
    // version 2: negative screen color components count as 0 in the screen key (not in the despill or
    // the luminance match)
    void setPositiveScreenKey(bool positiveScreenKey) { _positiveScreenKey = positiveScreenKey; }
    // version 2: the masks combine with the matte as coverages (the outside mask m multiplies it by 1 - m,
    // the inside mask gives alpha + m - alpha m and blends the colour towards the opaque pixel), and the
    // Source replace method restores the colour removed by the screen subtraction (PIK.md, sections 5 to 7)
    void setCoverageMasks(bool coverageMasks) { _coverageMasks = coverageMasks; }

    void setSrcImgs(const Image *fgImg,
                    const Image *pfgImg,
                    const Image *cImg,
                    const Image *bgImg,
                    const Image *inMaskImg,
                    const Image *outMaskImg)
    {
        _fgImg = fgImg;
        _pfgImg = pfgImg;
        _cImg = cImg;
        _bgImg = bgImg;
        _inMaskImg = inMaskImg;
        _outMaskImg = outMaskImg;
    }

    void setValues(ScreenTypeEnum screenType, // Screen Type: The type of background screen used for the key.
                   const OfxRGBColourD& color,
                   double redWeight, // Red Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
                   double blueGreenWeight, // Blue/Green Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
                   const OfxRGBColourD& alphaBias,
                   const OfxRGBColourD& despillBias,
                   bool lmEnable, // Luminance Match Enable: Adds a luminance factor to the color difference algorithm.
                   double level, // Screen Range: Helps retain blacks and shadows.
                   double luma, // Luminance Level: the weight of the screen excess in the Luminance Match luminances.
                   bool llEnable, // Luminance Level Enable: Enables the Luminance Level.
                   bool autolevels, // Autolevels: Removes hard edges from the matte.
                   bool yellow, // Yellow: Override autolevel with yellow component.
                   bool cyan, // Cyan: Override autolevel with cyan component.
                   bool magenta, // Magenta: Override autolevel with magenta component.
                   bool ss, // Screen Subtraction: Have the keyer subtract the foreground or just premult.
                   bool clampAlpha, // Clamp: Clamp matte to 0-1.
                   double screenClipMin,
                   double screenClipMax,
                   ReplaceEnum screenReplace,
                   const OfxRGBColourD& screenReplaceColor,
                   SourceAlphaEnum sourceAlpha,
                   ReplaceEnum insideReplace,
                   const OfxRGBColourD& insideReplaceColor,
                   bool noKey, // No Key: Apply background luminance and chroma to Fg rgba input - no key is pulled.
                   bool ubl, // Use Bg Lum: Have the output rgb be biased by the bg luminance.
                   bool ubc, // Use Bg Chroma: Have the output rgb be biased by the bg chroma.
                   ColorspaceEnum colorspace,
                   OutputModeEnum outputMode,
                   bool legacyColorspace) // PIK 1.x: the replace colors and Bg always use Rec. 709
    {
        _colorspace = colorspace;
        _legacyColorspace = legacyColorspace;
        // all colors are normalized with unit luminance.
        // The biases are always normalized with the Rec. 709 luminance, whatever the Colorspace (as in
        // PIK 1.x, where the Colorspace parameter was only set after the normalization): this cancels out
        // in the key and the despill, but not in the Clean Plate output with a Pick screen (C = color / alpha bias).
        // (a NaN bias gives 0.0001; a bias beyond the float range gives FLT_MAX)
        _alphaBias[0] = (float)clampToFloatRange( (std::max)(0.0001, alphaBias.r) );
        _alphaBias[1] = (float)clampToFloatRange( (std::max)(0.0001, alphaBias.g) );
        _alphaBias[2] = (float)clampToFloatRange( (std::max)(0.0001, alphaBias.b) );
        float l = luminance(eColorspaceRec709, _alphaBias);
        const bool biasesBounded = !(l <= FLT_MAX); // l is positive, finite or +inf
        if (biasesBounded) {
            // the luminance overflowed (issue #213: it gave alpha biases inf / inf = NaN): bound the
            // biases to [0.0001,FLT_MAX/2], so that l is finite and the normalized biases positive
            _alphaBias[0] = (float)biasInRange(alphaBias.r);
            _alphaBias[1] = (float)biasInRange(alphaBias.g);
            _alphaBias[2] = (float)biasInRange(alphaBias.b);
            l = luminance(eColorspaceRec709, _alphaBias);
        }
        _alphaBias[0] /= l;
        _alphaBias[1] /= l;
        _alphaBias[2] /= l;
        _despillBias[0] = (float)clampToFloatRange( (std::max)(0.0001, despillBias.r) );
        _despillBias[1] = (float)clampToFloatRange( (std::max)(0.0001, despillBias.g) );
        _despillBias[2] = (float)clampToFloatRange( (std::max)(0.0001, despillBias.b) );
        // (in the float range: a huge despill bias divided by a small l may overflow)
        _despillBias[0] = clampToFloatRange(_despillBias[0] / l);
        _despillBias[1] = clampToFloatRange(_despillBias[1] / l);
        _despillBias[2] = clampToFloatRange(_despillBias[2] / l);
        if (screenType == eScreenTypePick) {
            // (with the colour in the float range: a NaN component is 0)
            _screenType = (clampToFloatRange(color.g) / _alphaBias[1] > clampToFloatRange(color.b) / _alphaBias[2]) ? eScreenTypeGreen : eScreenTypeBlue;
            // (in the float range: the division may overflow it)
            _color[0] = (float)clampToFloatRange( clampToFloatRange(color.r) / _alphaBias[0] );
            _color[1] = (float)clampToFloatRange( clampToFloatRange(color.g) / _alphaBias[1] );
            _color[2] = (float)clampToFloatRange( clampToFloatRange(color.b) / _alphaBias[2] );
            _useColor = true;
        } else {
            _screenType = screenType;
            _useColor = false;
        }
        // in [-kWeightMax,kWeightMax] (about 1.3e269), so that the keys computed in double from samples
        // in the float range are finite (issue #213)
        _redWeight = clampToMagnitude<double>(redWeight, kWeightMax);
        _blueGreenWeight = clampToMagnitude<double>(blueGreenWeight, kWeightMax);
        rgbToXYZ(_colorspace, _toXYZAbs);
        {
            // the luminance coefficient of the screen channel, for the Luminance Level
            float unitScreen[3] = {0.f, 0.f, 0.f};
            unitScreen[screenChannel()] = 1.f;
            _screenCoefficient = luminance(_colorspace, unitScreen);
        }
        rgbToXYZ(_legacyColorspace ? eColorspaceRec709 : _colorspace, _bgToXYZAbs);
        xyzToRGB(_colorspace, _toRGBAbs);
        _lmEnable = lmEnable;
        _level = level;
        _luma = luma;
        _llEnable = llEnable;
        _autolevels = autolevels;
        _yellow = yellow;
        _cyan = cyan;
        _magenta = magenta;
        _ss = ss;
        _clampAlpha = clampAlpha;
        _screenClipMin = screenClipMin;
        _screenClipMax = (std::max)(screenClipMin + 0.0001, screenClipMax); // avoid divisions by zero
        _screenReplace = screenReplace;
        if ( (screenReplace == eReplaceHardColor) || (screenReplace == eReplaceSoftColor) ) {
            _screenReplaceColor[0] = (float)clampToFloatRange(screenReplaceColor.r);
            _screenReplaceColor[1] = (float)clampToFloatRange(screenReplaceColor.g);
            _screenReplaceColor[2] = (float)clampToFloatRange(screenReplaceColor.b);
            // only normalize if the replace method is soft color
            if (screenReplace == eReplaceSoftColor) {
                normalizeReplaceColor(_screenReplaceColor);
            }
        }
        _sourceAlpha = sourceAlpha;
        _insideReplace = insideReplace;
        if ( (insideReplace == eReplaceHardColor) || (insideReplace == eReplaceSoftColor) ) {
            _insideReplaceColor[0] = (float)clampToFloatRange(insideReplaceColor.r);
            _insideReplaceColor[1] = (float)clampToFloatRange(insideReplaceColor.g);
            _insideReplaceColor[2] = (float)clampToFloatRange(insideReplaceColor.b);
            // only normalize if the replace method is soft color
            if (insideReplace == eReplaceSoftColor) {
                normalizeReplaceColor(_insideReplaceColor);
            }
        }
        _noKey = noKey;
        _ubl = ubl;
        _ubc = ubc;
        _outputMode = outputMode;
    } // setValues

protected:
    // Luminance Match with a Screen Range of 0 or less (or NaN): the matte is opaque, without screen subtraction
    bool lumMatchOpaque() const { return _lmEnable && !(_level > 0.); }

    // the index of the screen channel (green or blue)
    int screenChannel() const { return (_screenType == eScreenTypeGreen) ? 1 : 2; }

    // the matte of the color p against the screen color c (both finite), for the screen type:
    // 1 if the screen key of c or p is zero or negative, else 1 - (key of p) / (key of c), in the float range.
    // The key of a color is, for a green screen, g - r * redWeight - b * blueGreenWeight.
    float keyAlpha(const float p[3],
                   const float c[3]) const
    {
        // the key channel, then the channel weighted by Red Weight, then the one by Blue/Green Weight
        const int k = screenChannel();
        const int o = 3 - k;
        if (c[k] <= 0.) {
            return 1.;
        }
        //alpha = (Ag-Ar*rw-Ab*gbw)<=0?1:clamp(1-(Ag-Ar*rw-Ab*gbw)/(Bg-Br*rw-Bb*gbw))
        //A is pfg and B is c.
        const double pKey = p[k] - p[0] * _redWeight - p[o] * _blueGreenWeight;
        if (pKey <= 0.) {
            return 1.;
        }
        // (version 2: negative components of c count as 0; c[k] is positive here)
        const double c0 = _positiveScreenKey ? (std::max)(c[0], 0.f) : c[0];
        const double cO = _positiveScreenKey ? (std::max)(c[o], 0.f) : c[o];
        const double cKey = c[k] - c0 * _redWeight - cO * _blueGreenWeight;
        if (cKey <= 0.) {
            return 1.;
        }

        // pKey and cKey are finite and positive, so this is finite or -inf (an overflow): in the float range
        return clampToFloatRange(1. - pKey / cKey);
    }

    // Autolevels: in the color used for the matte, the two non-screen channels are lowered to the smallest
    // of the three channels, unless an override keeps one: on a blue screen, Magenta keeps red and Cyan
    // green, up to blue; on a green screen, Cyan keeps blue up to green, and Yellow keeps red, with the part
    // above green halved (issue #281).
    void autolevels(float p[3]) const
    {
        const float smallest = (std::min)( (std::min)(p[0], p[1]), p[2] );
        if (_screenType == eScreenTypeBlue) {
            p[0] = _magenta ? (std::min)(p[0], p[2]) : smallest;
            p[1] = _cyan ? (std::min)(p[1], p[2]) : smallest;
        } else {
            // (the half sum, rather than the sum halved, cannot overflow)
            p[0] = _yellow ? ( (p[0] > p[1]) ? (p[0] / 2.f + p[1] / 2.f) : p[0] ) : smallest;
            p[2] = _cyan ? (std::min)(p[2], p[1]) : smallest;
        }
    }

    // the excess of the screen channel of p over the larger of the two other channels, in [0,1]
    double screenExcess(const float p[3]) const
    {
        const int k = screenChannel();
        const double excess = static_cast<double>(p[k]) - (std::max)(p[0], p[3 - k]);

        return std::clamp(excess, 0., 1.);
    }

    // the luminance used by Luminance Match: with the Luminance Level enabled, the screen excess of p
    // is weighted by the Luminance Level instead of the luminance coefficient of the screen channel
    double matchLuminance(const float p[3]) const
    {
        const double y = luminanceFinite(_colorspace, _toXYZAbs, p);
        if (!_llEnable) {
            return y;
        }
        return y + screenExcess(p) * (_luma - _screenCoefficient);
    }

    // Luminance Match (not lumMatchOpaque()): the color used for the matte divided by the Screen Range, and
    // where its luminance is above that of the screen color times the Screen Range, scaled to the
    // luminance of the screen color instead (in the float range). With the Luminance Level, the
    // luminances are those of matchLuminance(). It is only divided by the Screen Range if either luminance
    // is not positive.
    std::array<float, 3> luminanceMatch(const float p[3],
                                        const float c[3]) const
    {
        assert( !lumMatchOpaque() );
        const float cLevel[3] = { static_cast<float>( clampToFloatRange(c[0] * _level) ),
                                  static_cast<float>( clampToFloatRange(c[1] * _level) ),
                                  static_cast<float>( clampToFloatRange(c[2] * _level) ) };
        const double pY = matchLuminance(p);
        const double cY = matchLuminance(cLevel);
        double scale = 1. / _level;
        if ( (pY > 0.) && (cY > 0.) && (cY < pY) ) {
            scale = (cY / pY) / _level;
        }

        return { static_cast<float>( clampToFloatRange(p[0] * scale) ),
                 static_cast<float>( clampToFloatRange(p[1] * scale) ),
                 static_cast<float>( clampToFloatRange(p[2] * scale) ) };
    }

    // The stages of the keyer, numbered in the order keyPixel() runs them (PIK.md describes each one). Each is a
    // function named after what it computes.

    // the two mattes of the key stage (pullKey())
    struct Mattes
    {
        float alpha; // the matte (with Luminance Match and Autolevels)
        float alphaKey; // the matte used by the screen subtraction (without Luminance Match)
    };

    // Stage 2, the key: the colour-difference matte of the PFg colour pfg against the screen colour c
    // (keyAlpha()), with Autolevels and Luminance Match; with No Key, the alpha of Fg.
    Mattes pullKey(const float fg[4],
                   const float pfg[4],
                   const float c[4]) const
    {
        Mattes m = {0.f, 0.f};

        if (_noKey) {
            m.alpha = m.alphaKey = fg[3];
        } else {
            float key[3] = {pfg[0], pfg[1], pfg[2]};
            if (_autolevels) {
                autolevels(key);
            }
            if ( lumMatchOpaque() ) {
                m.alpha = m.alphaKey = 1.;
            } else {
                m.alpha = m.alphaKey = keyAlpha(key, c);
                if (_lmEnable) {
                    m.alpha = keyAlpha(luminanceMatch(key, c).data(), c);
                }
            }
        } // if (!_noKey)

        return m;
    }

    // Stage 3, the screen subtraction (despill): the Fg colour minus 1 - alphaKey times the screen colour
    // (divided by the despill bias), clamped at 0. With the matte without Luminance Match (or the opaque
    // matte of lumMatchOpaque(), which leaves Fg unchanged). It is also computed without screen
    // subtraction (Screen Subtraction off), since RGBA Legal uses it.
    void despill(const float fg[4],
                 const float c[4],
                 float alphaKey,
                 float despilled[3]) const
    {
        for (int i = 0; i < 3; ++i) {
            despilled[i] = fg[i];
        }
        if (alphaKey < 1) {
            for (int i = 0; i < 3; ++i) {
                // (alphaKey - 1 is finite and nonzero, so this is finite or +-inf: in the float range)
                float v = clampToFloatRange(fg[i] + c[i] * _despillBias[i] * (alphaKey - 1.));
                despilled[i] = v < 0. ? 0 : v;
            }
        }
    }

    // the output modes that output a colour (and use the Screen Replace and Inside Replace colours)
    bool outputsColor() const
    {
        return _outputMode == eOutputModePremultiplied ||
               _outputMode == eOutputModeUnpremultiplied ||
               _outputMode == eOutputModeComposite;
    }

    // The colour at the end of stage 4, before the matte refinements, which the replace colours start
    // from (version 2): the screen-subtracted colour, or Fg premultiplied by the matte without Screen
    // Subtraction.
    struct Stage4
    {
        float color[3]; // the colour D0
        float removedAlpha; // the matte that D0 is the colour of: the one the screen subtraction used, in [0, 1]
    };

    // Screen Replace and Inside Replace: where a matte operation raised the alpha from `from` (at least 0) by
    // diff, add diff times the replace colour (Soft Color: scaled by the luminance of fg) to out. Source
    // adds diff times the Fg colour in version 1; in version 2, it puts back the fraction diff / (1 - from)
    // of the colour that stage 4 removed from Fg, F - D0, so that raising the matte to 1 gives F.
    void addReplaceColor(ReplaceEnum replace,
                         const float replaceColor[3],
                         const float fg[4],
                         const Stage4& stage4,
                         float from,
                         float diff,
                         float out[4]) const
    {
        switch (replace) {
            case eReplaceNone:
                // do nothing
                break;

            case eReplaceSource:
                if (_coverageMasks) {
                    // diff <= 1 - from, since the matte is raised to at most 1: the fraction is in [0, 1]
                    const double fraction = (from < 1.) ? (std::min)(diff / (1. - from), 1.) : 0.;
                    for (int i = 0; i < 3; ++i) {
                        out[i] = clampToFloatRange( out[i] + clampToFloatRange( (static_cast<double>(fg[i]) - stage4.color[i]) * fraction ) );
                    }
                    break;
                }
                // (all finite: the sum is finite or +-inf, kept in the float range)
                for (int i = 0; i < 3; ++i) {
                    out[i] = clampToFloatRange(out[i] + fg[i] * diff);
                }
                break;

            case eReplaceHardColor:
                for (int i = 0; i < 3; ++i) {
                    out[i] = clampToFloatRange(out[i] + replaceColor[i] * diff);
                }
                break;

            case eReplaceSoftColor: {
                // match the luminance of fg
                // (the factors are kept in the float range: inf * 0 would give NaN)
                for (int i = 0; i < 3; ++i) {
                    out[i] = clampToFloatRange( out[i] + clampToFloatRange(replaceColor[i] * diff) * luminanceFinite(_colorspace, _toXYZAbs, fg) );
                }
                break;
            }
        }
    }

    // Stage 4, the end: without screen subtraction, the colour out (Fg) is premultiplied by the matte, so
    // that the clip and the masks scale it and the replace colours add to it, as they do with the
    // screen-subtracted colour, which is already premultiplied. A negative matte (Clamp off) gives no colour.
    static void premultiplyFg(float alpha,
                              float out[4])
    {
        const float a = (std::max)(alpha, 0.f);

        for (int i = 0; i < 3; ++i) {
            out[i] = clampToFloatRange(out[i] * a);
        }
    }

    // Stage 5, the screen matte: Clip Black and Clip White. The clip function is piecewise linear and
    // continuous: 0 from 0 to screenClipMin, 0 to 1 from screenClipMin to screenClipMax, 1 from
    // screenClipMax to 1. Where it raises the alpha, Screen Replace adds colour for the part of the raise
    // above 0; where it lowers it, the colour is premultiplied again. Updates the status (green where the
    // alpha changed). The matte is in [0, 1] afterwards, even with Clamp off.
    void clipScreenMatte(float& alpha,
                         const float fg[4],
                         const Stage4& stage4,
                         float out[4],
                         float status[4]) const
    {
        float alphaClipped;

        if (alpha <= _screenClipMin) {
            alphaClipped = 0.;
        } else if (alpha >= _screenClipMax) {
            alphaClipped = 1.;
        } else {
            alphaClipped = (alpha - _screenClipMin) / (_screenClipMax - _screenClipMin);
        }

        if (alphaClipped > alpha) {
            float diff = alphaClipped - alpha;
            // method 1
            status[1] += diff / 2.;
            // method 2
            //status[0] = diff;
            //status[1] = 1;
            //status[2] = diff;

            // the replace colour fills only the part of the raise above 0: a negative matte (Clamp off)
            // has no colour to make up for
            const float replaceDiff = alphaClipped - (std::max)(alpha, 0.f);
            if ( outputsColor() && (replaceDiff > 0.) ) {
                addReplaceColor(_screenReplace, _screenReplaceColor, fg, stage4, (std::max)(alpha, 0.f), replaceDiff, out);
            }
            alpha = alphaClipped;
        } else if (alphaClipped < alpha) {
            assert(alpha > 0.);
            if (alphaClipped == 0.) {
                status[0] = 0.;
                status[1] = (alpha - alphaClipped) / 2.;
                status[2] = 0.;
            } else {
                status[0] = 0.5 - (alpha - alphaClipped) / 2.;
                status[1] = 0.5;
                status[2] = 0.5 - (alpha - alphaClipped) / 2.;
            }
            // re-premultiply output
            for (int i = 0; i < 3; ++i) {
                out[i] = clampToFloatRange(out[i] * alphaClipped / alpha); // no division by zero: alpha > 0
            }
            alpha = alphaClipped;
        }
    }

    // Stage 6, the inside mask. Version 2: the matte is the union of the two coverages, alpha + m - alpha m,
    // and the colour is blended by m towards the opaque pixel, the stage 4 colour raised from its matte to 1
    // with Inside Replace (Source gives Fg). Version 1: the alpha is raised to the inside mask, and Inside
    // Replace adds colour for the raise. The outside mask has priority over the inside mask, so the inside
    // mask is applied first. Updates the status (blue where it applies).
    void applyInsideMask(float inMask,
                         float& alpha,
                         const float fg[4],
                         const Stage4& stage4,
                         float out[4],
                         float status[4]) const
    {
        assert(alpha >= 0. && alpha <= 1.); // clipScreenMatte() leaves the matte in [0, 1]
        if (_coverageMasks) {
            if (inMask <= 0.) {
                return;
            }
            const float raised = alpha + inMask * (1.f - alpha);
            status[2] += (raised - alpha) / 2.;
            if ( outputsColor() ) {
                float opaque[4] = {stage4.color[0], stage4.color[1], stage4.color[2], 1.f};
                addReplaceColor(_insideReplace, _insideReplaceColor, fg, stage4, stage4.removedAlpha, 1.f - stage4.removedAlpha, opaque);
                for (int i = 0; i < 3; ++i) {
                    // (both finite: the difference is finite or +-inf, kept in the float range)
                    out[i] = clampToFloatRange( out[i] + inMask * clampToFloatRange(static_cast<double>(opaque[i]) - out[i]) );
                }
            }
            alpha = raised;

            return;
        }
        if ( (inMask > 0.) && (alpha < inMask) ) {
            float diff = inMask - alpha;
            // method 1
            status[2] += diff / 2.;
            // method 2
            //status[0] = diff;
            //status[1] = diff;
            //status[2] = 1;

            if ( outputsColor() ) {
                addReplaceColor(_insideReplace, _insideReplaceColor, fg, stage4, alpha, diff, out);
            }
            alpha = inMask;
        }
    }

    // Stage 7, the outside mask. Version 2: the matte and the colour are multiplied by 1 - outside mask.
    // Version 1: the alpha is lowered to 1 - outside mask where it is above, and the colour premultiplied
    // again. Updates the status (red where it applies).
    void applyOutsideMask(float outMask,
                          float& alpha,
                          float out[4],
                          float status[4]) const
    {
        if (_coverageMasks) {
            if (outMask <= 0.) {
                return;
            }
            const float lowered = alpha * (1.f - outMask);
            status[1] -= (alpha - lowered) / 2.;
            status[2] -= (alpha - lowered) / 2.;
            if ( outputsColor() ) {
                for (int i = 0; i < 3; ++i) {
                    out[i] = out[i] * (1.f - outMask);
                }
            }
            alpha = lowered;

            return;
        }
        if ( (outMask > 0.) && (alpha > 1. - outMask) ) {
            assert(alpha > 0.);
            status[1] -= ( alpha - (1. - outMask) ) / 2.;
            status[2] -= ( alpha - (1. - outMask) ) / 2.;
            if ( outputsColor() ) {
                // re-premultiply output
                for (int i = 0; i < 3; ++i) {
                    out[i] = out[i] * (1. - outMask) / alpha; // no division by zero: alpha > 0
                }
            }
            alpha = 1. - outMask;
        }
    }

    // a colour in the CIE xyY colour space: its luminance Y and its chromaticity (x, y)
    struct ColorxyY
    {
        float Y;
        float x;
        float y;
    };

    // Stage 9 (Use Bg Luminance and Chroma), from RGB in a colorspace to xyY: rgb is bounded if the
    // conversion to XYZ could overflow (see conversionCantOverflow), toXYZAbs being the absolute values
    // of the coefficients of that conversion. Black and colours with X + Y + Z <= 0 have x = y = 0.
    static ColorxyY rgbToxyY(ColorspaceEnum colorspace,
                             const double toXYZAbs[3][3],
                             const float rgbIn[3])
    {
        float X, Y, Z, x, y, XYZ, invXYZ;
        // (bounded if the conversion could overflow, see conversionCantOverflow)
        float rgb[3];

        conversionInput(toXYZAbs, rgbIn, kRGBConversionMax, rgb);
        const float r = rgb[0], g = rgb[1], b = rgb[2];
        switch (colorspace) {
        case eColorspaceRec709:
        default:
            Color::rgb709_to_xyz(r, g, b, &X, &Y, &Z);
            break;

        case eColorspaceRec2020:
            Color::rgb2020_to_xyz(r, g, b, &X, &Y, &Z);
            break;

        case eColorspaceACESAP0:
            Color::rgbACESAP0_to_xyz(r, g, b, &X, &Y, &Z);
            break;

        case eColorspaceACESAP1:
            Color::rgbACESAP1_to_xyz(r, g, b, &X, &Y, &Z);
            break;
        }
        // (X, Y and Z are finite: the sum is finite or +-inf, and 1/XYZ may overflow)
        XYZ = X + Y + Z;
        invXYZ = XYZ <= 0 ? 0. : clampToFloatRange(1. / XYZ);
        // convert to xyY
        x = clampToFloatRange(X * invXYZ);
        y = clampToFloatRange(Y * invXYZ);

        return ColorxyY{Y, x, y};
    }

    // The inverse of rgbToxyY(), with the colorspace of the output (the XYZ input is bounded if the
    // conversion could overflow).
    void xyYToRGB(const ColorxyY& c,
                  float out[3]) const
    {
        float Y = c.Y;
        // (X is finite or +-inf, Z is finite in double: in the float range)
        float X = (c.y == 0.) ? 0. : clampToFloatRange(c.x * Y / c.y);
        float Z = (c.y == 0.) ? 0. : clampToFloatRange( (1. - c.x - c.y) * Y / c.y );
        // bounded if the conversion could overflow (see conversionCantOverflow)
        {
            const float xyz[3] = {X, Y, Z};
            float xyzIn[3];
            conversionInput(_toRGBAbs, xyz, kXYZConversionMax, xyzIn);
            X = xyzIn[0];
            Y = xyzIn[1];
            Z = xyzIn[2];
        }

        switch (_colorspace) {
        case eColorspaceRec709:
        default:
            Color::xyz_to_rgb709(X, Y, Z, &out[0], &out[1], &out[2]);
            break;

        case eColorspaceRec2020:
            Color::xyz_to_rgb2020(X, Y, Z, &out[0], &out[1], &out[2]);
            break;

        case eColorspaceACESAP0:
            Color::xyz_to_rgbACESAP0(X, Y, Z, &out[0], &out[1], &out[2]);
            break;

        case eColorspaceACESAP1:
            Color::xyz_to_rgbACESAP1(X, Y, Z, &out[0], &out[1], &out[2]);
            break;
        }
    }

    // Stage 9, Use Bg Luminance and Use Bg Chroma, on the premultiplied output colour out (its alpha in
    // out[3]): in xyY, its chromaticity is mixed with that of Bg by the alpha (Use Bg Chroma, where Bg
    // is not black), and its luminance scaled by a mix of 1 and 5.38845 times the luminance of Bg (Use
    // Bg Luminance).
    void applyBgLuminanceChroma(float out[4],
                                const float bg[4]) const
    {
        // we use the CIE xyZ colorspace to separate luminance from chrominance
        ColorxyY o = rgbToxyY(_colorspace, _toXYZAbs, out);
        // PIK 1.x: Bg was always converted from Rec. 709
        const ColorxyY b = rgbToxyY(_legacyColorspace ? eColorspaceRec709 : _colorspace, _bgToXYZAbs, bg);

        // mix
        float a = (std::max)(0.f, out[3]);
        if ( _ubc && (b.Y > 0.) ) {
            // (a may be above 1 without Clamp: each product is finite or +-inf, so the
            // second one is kept in the float range, so that the sum is never inf - inf)
            o.x = clampToFloatRange( a * o.x + clampToFloatRange( (1 - a) * b.x ) );
            o.y = clampToFloatRange( a * o.y + clampToFloatRange( (1 - a) * b.y ) );
        }
        if (_ubl) {
            // magic number (to look like IBK, really)
            // (computed in double, where it is finite: in the float range)
            o.Y = clampToFloatRange( o.Y * (a * 1 + (1 - a) * 5.38845 * b.Y) );
        }

        // convert to RGB
        xyYToRGB(o, out);
    }

    // Stage 8, the output modes after the masks. Returns false if out is final (Status,
    // Combined Matte, Intermediate), else true, and then sets the alpha (the colour is already
    // premultiplied).
    bool outputMatteOrSetAlpha(float alpha,
                               const float fg[4],
                               const float status[4],
                               float out[4]) const
    {
        if (_outputMode == eOutputModeStatus) {
            for (int i = 0; i < 4; ++i) {
                out[i] = status[i];
            }

            return false;
        }
        if (_outputMode == eOutputModeCombinedMatte) {
            for (int i = 0; i < 3; ++i) {
                out[i] = alpha;
            }
            out[3] = 1.;

            return false;
        }
        if (_outputMode == eOutputModeIntermediate) {
            for (int i = 0; i < 3; ++i) {
                out[i] = fg[i];
            }
            out[3] = alpha;

            return false;
        }

        out[3] = alpha;

        return true;
    }

    // Stage 10, the Unpremultiplied and Composite outputs (Premultiplied is out itself): the colour
    // divided by the alpha, or the output over Bg.
    void unpremultiplyOrComposite(const float bg[4],
                                  float out[4]) const
    {
        if (_outputMode == eOutputModeUnpremultiplied) {
            if (out[3] <= 0) {
                for (int i = 0; i < 3; ++i) {
                    out[i] = 0;
                }
            } else {
                for (int i = 0; i < 3; ++i) {
                    out[i] = clampToFloatRange(out[i] / out[3]);
                }
            }
        } else if (_outputMode == eOutputModeComposite) {
            if (out[3] <= 0) {
                for (int i = 0; i < 4; ++i) {
                    out[i] = bg[i];
                }
            } else {
                // (all finite: the sum is finite or +-inf, kept in the float range)
                for (int i = 0; i < 4; ++i) {
                    out[i] = clampToFloatRange(out[i] + bg[i] * (1 - out[3]));
                }
            }
        }
    }

    // The keyer on one pixel, stages 2 to 10, from the finite input colours fg (Fg), pfg (PFg, or Fg if
    // it is not connected), c (the screen colour: C, or the Pick colour), bg (Bg) and the masks: the
    // output colour out (RGBA, before its conversion to the output depth).
    void keyPixel(const float fg[4],
                  const float pfg[4],
                  const float c[4],
                  const float bg[4],
                  float inMask,
                  float outMask,
                  float out[4]) const
    {
        float status[4] = {0., 0., 0., 1.}; // only used for status output

        const Mattes mattes = pullKey(fg, pfg, c);
        float alpha = mattes.alpha;
        float despilled[3];

        despill(fg, c, mattes.alphaKey, despilled);
        for (int i = 0; i < 3; ++i) {
            out[i] = _ss ? despilled[i] : fg[i];
        }
        if (_rgbal && !_noKey) {
            // Stage 4, RGBA Legal: the alpha is at least the luminance of the screen-subtracted color, also
            // without screen subtraction (the output is then Fg times this alpha)
            alpha = (std::max)( alpha, luminanceFinite(_colorspace, _toXYZAbs, despilled) );
        }
        if (_outputMode == eOutputModeScreenMatte) {
            for (int i = 0; i < 3; ++i) {
                out[i] = alpha;
            }
            out[3] = 1.;

            return;
        }

        if (alpha <= 0) {
            status[0] = status[1] = status[2] = 0.;
        } else if (alpha >= 1.) {
            status[0] = status[1] = status[2] = 1.;
        } else {
            status[0] = status[1] = status[2] = 0.5;
        }

        if (_clampAlpha) {
            if (alpha < 0.) {
                alpha = 0.;
            } else if (alpha > 1.) {
                alpha = 1.;
            }
        }

        if (!_ss) {
            premultiplyFg(alpha, out);
        }
        // the colour that the replace colours start from (version 2)
        const Stage4 stage4 = { {out[0], out[1], out[2]}, std::clamp(_ss ? mattes.alphaKey : alpha, 0.f, 1.f) };
        clipScreenMatte(alpha, fg, stage4, out, status);
        applyInsideMask(inMask, alpha, fg, stage4, out, status);
        applyOutsideMask(outMask, alpha, out, status);

        if ( !outputMatteOrSetAlpha(alpha, fg, status, out) ) {
            return;
        }
        if (_ubl || _ubc) {
            applyBgLuminanceChroma(out, bg);
        }
        unpremultiplyOrComposite(bg, out);
    }

private:
    // a bias in [0.0001,FLT_MAX/2], NaN gives 0.0001 (only used if the luminance of the biases overflows)
    static double biasInRange(double bias)
    {
        return (bias > 0.0001) ? ( (bias < kRGBConversionMax) ? bias : kRGBConversionMax ) : 0.0001;
    }

    // normalize a Soft Color replace color to unit luminance
    void normalizeReplaceColor(float color[3]) const
    {
        float l;
        if (_legacyColorspace) {
            // PIK 1.x: always the Rec. 709 luminance
            l = luminance(eColorspaceRec709, color);
        } else {
            l = luminance(_colorspace, color);
            // ACES AP0 has a negative blue coefficient, so that the luminance of an ordinary bluish
            // color may be tiny or negative (e.g. 0,0.1,1), giving a huge or negated color:
            // use the Rec. 709 luminance (all coefficients positive) for such a color. With
            // Rec. 709, this computes the same luminance again, so that it renders as PIK 1.x.
            if ( !( l > 1e-3 * (std::abs(color[0]) + std::abs(color[1]) + std::abs(color[2])) ) ) {
                l = luminance(eColorspaceRec709, color);
            }
        }
        if (std::abs(l) < kReplaceColorLuminanceMin) {
            // black, or a color with (almost) zero luminance (with negative components),
            // which can't be normalized (0/0 is NaN, or a huge color): use white, as for black
            color[0] = color[1] = color[2] = 1.;
        } else {
            // (in the float range: the division may overflow it)
            color[0] = clampToFloatRange(color[0] / l);
            color[1] = clampToFloatRange(color[1] / l);
            color[2] = clampToFloatRange(color[2] / l);
        }
    }
};


template<class PIX, int maxValue>
static PIX
floatToSample(float value)
{
    if (maxValue == 1) {
        return PIX(value);
    }
    if (value <= 0) {
        return 0;
    } else if (value >= 1.) {
        return maxValue;
    }

    return PIX(value * maxValue + 0.5f);
}

template<class PIX, int maxValue>
static PIX
floatToSample(double value)
{
    if (maxValue == 1) {
        return PIX(value);
    }
    if (value <= 0) {
        return 0;
    } else if (value >= 1.) {
        return maxValue;
    }

    return PIX(value * maxValue + 0.5);
}

template <class PIX, int nComponents, int maxValue>
class PIKProcessor
    : public PIKProcessorBase
{
public:
    PIKProcessor(ImageEffect &instance)
        : PIKProcessorBase(instance)
    {
    }

private:
    // the number of components of img (RGBA or RGB), 0 if there is no image
    static int componentCount(const Image* img)
    {
        return img ? (img->getPixelComponents() == ePixelComponentRGBA ? 4 : 3) : 0;
    }

    // Every pixel of the window set by setPixel(dstPix).
    template<class SetPixel>
    void fillWindow(const OfxRectI& procWindow,
                    SetPixel setPixel)
    {
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                setPixel(dstPix);
            }
        }
    }

    // The outputs that copy samples of one image: copySample(pix, dstPix) where img has a sample, 0
    // elsewhere (and everywhere if there is no image).
    template<class CopySample>
    void copyFromImage(const OfxRectI& procWindow,
                       const Image* img,
                       CopySample copySample)
    {
        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                const PIX *pix = (const PIX *)  (img ? img->getPixelAddress(x, y) : 0 );
                if (!pix) {
                    for (int i = 0; i < nComponents; ++i) {
                        dstPix[i] = PIX();
                    }
                } else {
                    copySample(pix, dstPix);
                }
            }
        }
    }

    // Stage 1, the outputs that show an input (Source, Source Alpha, Clean Plate, Inside Mask, Outside
    // Mask), without keying: non-finite float samples are made finite (see finiteSample), and an
    // input without alpha has an opaque alpha. Returns false for the other output modes.
    bool outputInput(const OfxRectI& procWindow)
    {
        // the RGB of pix and its alpha (opaque if comps is 3)
        auto copyColor = [](int comps) {
            return [comps](const PIX* pix, PIX* dstPix) {
                for (int i = 0; i < 3; ++i) {
                    dstPix[i] = finiteSample<PIX, maxValue>(pix[i]);
                }
                if (nComponents == 4) {
                    if (comps == 4) {
                        dstPix[3] = finiteSample<PIX, maxValue>(pix[3]);
                    } else {
                        dstPix[3] = maxValue;
                    }
                }
            };
        };
        // channel ch of pix as a grey level, with an opaque alpha
        auto copyChannelAsGrey = [](int ch) {
            return [ch](const PIX* pix, PIX* dstPix) {
                for (int i = 0; i < 3; ++i) {
                    dstPix[i] = finiteSample<PIX, maxValue>(pix[ch]);
                }
                if (nComponents == 4) {
                    dstPix[3] = maxValue;
                }
            };
        };
        const Image *source = _pfgImg ? _pfgImg : _fgImg;

        switch (_outputMode) {
        case eOutputModeSource:
            copyFromImage( procWindow, source, copyColor( componentCount(source) ) );

            return true;

        case eOutputModeSourceAlpha:
            if (componentCount(source) == 3) {
                // no alpha
                fillWindow(procWindow, [](PIX* dstPix) {
                    for (int i = 0; i < nComponents; ++i) {
                        dstPix[i] = maxValue;
                    }
                });
            } else {
                // src has alpha
                assert(componentCount(source) == 4);
                copyFromImage( procWindow, source, copyChannelAsGrey(3) );
            }

            return true;

        case eOutputModeCleanPlate:
            if (!_cImg) {
                // the Pick colour (divided by the alpha bias), opaque
                const float c[4] = {_color[0], _color[1], _color[2], 1.};
                fillWindow(procWindow, [&c](PIX* dstPix) {
                    for (int i = 0; i < nComponents; ++i) {
                        dstPix[i] = floatToSample<PIX, maxValue>(c[i]);
                    }
                });
            } else {
                copyFromImage( procWindow, _cImg, copyColor( componentCount(_cImg) ) );
            }

            return true;

        case eOutputModeInsideMask:
            copyFromImage( procWindow, _inMaskImg, copyChannelAsGrey(0) );

            return true;

        case eOutputModeOutsideMask:
            copyFromImage( procWindow, _outMaskImg, copyChannelAsGrey(0) );

            return true;

        default:

            return false;
        }
    }

    // Stage 1, the samples of a pixel (comps components) as finite floats: NaN gives 0, +-inf gives
    // +-FLT_MAX (see clampToFloatRange); the colour divided by the (positive) alpha bias if
    // divideByAlphaBias, in the float range. Components that pix does not have are left as they are.
    void readPixel(const PIX* pix,
                   int comps,
                   bool divideByAlphaBias,
                   float v[4]) const
    {
        for (int i = 0; i < comps; ++i) {
            v[i] = finiteSampleToFloat<PIX, maxValue>(pix[i]);
            if ( divideByAlphaBias && (i < 3) ) {
                v[i] = clampToFloatRange(v[i] / _alphaBias[i]);
            }
        }
    }

    void multiThreadProcessImages(const OfxRectI& procWindow, const OfxPointD& rs) OVERRIDE FINAL
    {
        unused(rs);
        assert(nComponents == 4);
        assert(!_fgImg || _fgImg->getPixelComponents() == ePixelComponentRGBA || _fgImg->getPixelComponents() == ePixelComponentRGB);
        assert(!_pfgImg || _pfgImg->getPixelComponents() == ePixelComponentRGBA || _pfgImg->getPixelComponents() == ePixelComponentRGB);
        assert(!_cImg || _cImg->getPixelComponents() == ePixelComponentRGBA || _cImg->getPixelComponents() == ePixelComponentRGB);
        assert(!_bgImg || _bgImg->getPixelComponents() == ePixelComponentRGBA || _bgImg->getPixelComponents() == ePixelComponentRGB);
        //assert(_fgImg); // crashes with Nuke

        // first, handle the simple output modes (Source, Source Alpha, Clean Plate, Inside Mask, Outside Mask)
        if ( outputInput(procWindow) ) {
            return;
        }

        const int fgComponents = componentCount(_fgImg);
        const int pfgComponents = componentCount(_pfgImg);
        const int cComponents = componentCount(_cImg);
        const int bgComponents = componentCount(_bgImg);

        for (int y = procWindow.y1; y < procWindow.y2; ++y) {
            if ( _effect.abort() ) {
                break;
            }

            PIX *dstPix = (PIX *) _dstImg->getPixelAddress(procWindow.x1, y);
            assert(dstPix);

            for (int x = procWindow.x1; x < procWindow.x2; ++x, dstPix += nComponents) {
                const PIX *fgPix = (const PIX *)  ( (_fgImg) ? _fgImg->getPixelAddress(x, y) : 0 );
                const PIX *pfgPix = (const PIX *)  ( (!_noKey && _pfgImg) ? _pfgImg->getPixelAddress(x, y) : 0 );
                const PIX *cPix = (const PIX *)  ( (/*!_noKey &&*/ _cImg) ? _cImg->getPixelAddress(x, y) : 0 );
                const PIX *bgPix = (const PIX *)  ( ( ( _ubc || _ubl || (_outputMode == eOutputModeComposite) ) && _bgImg ) ? _bgImg->getPixelAddress(x, y) : 0 );
                const PIX *inMaskPix = (const PIX *)  (_inMaskImg ? _inMaskImg->getPixelAddress(x, y) : 0);
                const PIX *outMaskPix = (const PIX *)  (_outMaskImg ? _outMaskImg->getPixelAddress(x, y) : 0);
                const PIX *addedFgPix = (_sourceAlpha == eSourceAlphaAddToInsideMask) ? fgPix : nullptr;
                const float addedAlpha = KeyerUtils::insideMaskFromSource<PIX, maxValue>(addedFgPix, fgComponents == 4);
                // version 1: the larger of the inside mask and the Fg alpha; version 2: their union
                auto [inMask, outMask] =
                    KeyerUtils::masks<PIX, maxValue>( inMaskPix, outMaskPix, _coverageMasks ? 0.f : addedAlpha );
                if (_coverageMasks && addedFgPix) {
                    const float a = clampToUnit(addedAlpha);
                    inMask = inMask + a - inMask * a;
                }

                float fg[4] = {0., 0., 0., 1.};
                float pfg[4] = {0., 0., 0., 1.};
                float out[4] = {0., 0., 0., 1.};
                // Where an input has no sample (outside its region of definition), it is transparent black.
                // In the OFX Programming Reference, "The RoD is the maximum area that an image may have
                // pixels in" (Images and Clips); hosts "pad images with an appropriate amount of
                // black/transparent pixels" (Image Processing Architectures); and "If an effect is asked to
                // render outside of its region of definition, it should fill those pixels in with black
                // transparent pixels" (Rendering).
                // the screen colour: the Pick colour, or the sample of C
                float c[4] = {0., 0., 0., 0.};
                // the background: opaque where Bg has no alpha
                float bg[4] = {0., 0., 0., 0.};

                if (_useColor) {
                    for (int i = 0; i < 3; ++i) {
                        c[i] = _color[i];
                    }
                }
                if (fgPix) {
                    readPixel(fgPix, fgComponents, false, fg);
                }
                if (pfgPix) {
                    readPixel(pfgPix, pfgComponents, true, pfg);
                }
                if (cPix && !_useColor) {
                    readPixel(cPix, cComponents, true, c);
                }
                if (bgPix) {
                    readPixel(bgPix, bgComponents, false, bg);
                    if (bgComponents == 3) {
                        bg[3] = 1.;
                    }
                }

                if ( !fgPix && (_outputMode == eOutputModeComposite) ) {
                    // no foreground there, so the composite is Bg (the region of definition of Composite
                    // includes Bg's)
                    std::copy(bg, bg + 4, out);
                } else {
                    keyPixel(fg, pfg, c, bg, inMask, outMask, out);
                }

                for (int i = 0; i < nComponents; ++i) {
                    dstPix[i] = floatToSample<PIX, maxValue>(out[i]);
                }
            }
        }
    } // multiThreadProcessImages
};


////////////////////////////////////////////////////////////////////////////////
/** @brief The plugin that does our work */
class PIKPlugin
    : public ImageEffect
{
public:
    /** @brief ctor */
    PIKPlugin(OfxImageEffectHandle handle,
              unsigned int majorVersion)
        : ImageEffect(handle)
        , _dstClip(NULL)
        , _fgClip(NULL)
        , _pfgClip(NULL)
        , _cClip(NULL)
        , _bgClip(NULL)
        , _inMaskClip(NULL)
        , _outMaskClip(NULL)
        , _screenType(NULL)
        , _color(NULL)
        , _redWeight(NULL)
        , _blueGreenWeight(NULL)
        , _alphaBias(NULL)
        , _despillBias(NULL)
        , _despillBiasIsAlphaBias(NULL)
        , _lmEnable(NULL)
        , _level(NULL)
        , _luma(NULL)
        , _llEnable(NULL)
        , _autolevels(NULL)
        , _yellow(NULL)
        , _cyan(NULL)
        , _magenta(NULL)
        , _ss(NULL)
        , _clampAlpha(NULL)
        , _rgbal(NULL)
        , _screenClipMin(NULL)
        , _screenClipMax(NULL)
        , _screenReplace(NULL)
        , _screenReplaceColor(NULL)
        , _sourceAlpha(NULL)
        , _insideReplace(NULL)
        , _insideReplaceColor(NULL)
        , _noKey(NULL)
        , _ubl(NULL)
        , _ubc(NULL)
        , _colorspace(NULL)
        , _outputMode(NULL)
        , _majorVersion(majorVersion)
    {

        _dstClip = fetchClip(kOfxImageEffectOutputClipName);
        assert( _dstClip && (!_dstClip->isConnected() || _dstClip->getPixelComponents() == ePixelComponentRGBA) );
        // the filter context has a Source clip (mandated by the spec), which is the Fg input
        _fgClip = fetchClip(getContext() == eContextFilter ? kOfxImageEffectSimpleSourceClipName : kClipFg);
        assert( ( _fgClip && (!_fgClip->isConnected() || _fgClip->getPixelComponents() ==  ePixelComponentRGB ||
                              _fgClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _pfgClip = fetchClip(kClipPFg);
        assert( ( _pfgClip && (!_pfgClip->isConnected() || _pfgClip->getPixelComponents() ==  ePixelComponentRGB ||
                               _pfgClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _cClip = fetchClip(kClipC);
        assert( ( _cClip && (!_cClip->isConnected() || _cClip->getPixelComponents() ==  ePixelComponentRGB ||
                             _cClip->getPixelComponents() == ePixelComponentRGBA) ) );
        _bgClip = fetchClip(kClipBg);
        assert( _bgClip && (!_bgClip->isConnected() || _bgClip->getPixelComponents() == ePixelComponentRGB || _bgClip->getPixelComponents() == ePixelComponentRGBA) );
        _inMaskClip = fetchClip(kClipInsideMask);;
        assert( _inMaskClip && (!_inMaskClip->isConnected() || _inMaskClip->getPixelComponents() == ePixelComponentAlpha) );
        _outMaskClip = fetchClip(kClipOutsidemask);;
        assert( _outMaskClip && (!_outMaskClip->isConnected() || _outMaskClip->getPixelComponents() == ePixelComponentAlpha) );

        _screenType = fetchChoiceParam(kParamScreenType); // Screen Type: The type of background screen used for the key.
        _color = fetchRGBParam(kParamColor); // Screen Type: The type of background screen used for the key.
        _redWeight = fetchDoubleParam(kParamRedWeight); // Red Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
        _blueGreenWeight = fetchDoubleParam(kParamBlueGreenWeight); // Blue/Green Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
        _alphaBias = fetchRGBParam(kParamAlphaBias);
        _despillBias = fetchRGBParam(kParamDespillBias);
        _despillBiasIsAlphaBias = fetchBooleanParam(kParamDespillBiasIsAlphaBias);
        _lmEnable = fetchBooleanParam(kParamLMEnable); // Luminance Match Enable: Adds a luminance factor to the color difference algorithm.
        _level = fetchDoubleParam(kParamLevel); // Screen Range: Helps retain blacks and shadows.
        _luma = fetchDoubleParam(kParamLuma); // Luminance Level: the weight of the screen excess in the Luminance Match luminances.
        _llEnable = fetchBooleanParam(kParamLLEnable); // Luminance Level Enable: Enables the Luminance Level.
        _autolevels = fetchBooleanParam(kParamAutolevels); // Autolevels: Removes hard edges from the matte.
        _yellow = fetchBooleanParam(kParamYellow); // Yellow: Override autolevel with yellow component.
        _cyan = fetchBooleanParam(kParamCyan); // Cyan: Override autolevel with cyan component.
        _magenta = fetchBooleanParam(kParamMagenta); // Magenta: Override autolevel with magenta component.
        _ss = fetchBooleanParam(kParamSS); // Screen Subtraction: Have the keyer subtract the foreground or just premult.
        _clampAlpha = fetchBooleanParam(kParamClampAlpha); // Clamp: Clamp matte to 0-1.
        _rgbal = fetchBooleanParam(kParamRGBAL); // Legalize rgba relationship.
        _screenClipMin = fetchDoubleParam(kParamScreenClipMin);
        _screenClipMax = fetchDoubleParam(kParamScreenClipMax);
        _screenReplace = fetchChoiceParam(kParamScreenReplace);
        _screenReplaceColor = fetchRGBParam(kParamScreenReplaceColor);
        _sourceAlpha = fetchChoiceParam(kParamSourceAlpha);
        _insideReplace = fetchChoiceParam(kParamInsideReplace);
        _insideReplaceColor = fetchRGBParam(kParamInsideReplaceColor);
        _noKey = fetchBooleanParam(kParamNoKey); // No Key: Apply background luminance and chroma to Fg rgba input - no key is pulled.
        _ubl = fetchBooleanParam(kParamUBL); // Use Bg Lum: Have the output rgb be biased by the bg luminance.
        _ubc = fetchBooleanParam(kParamUBC); // Use Bg Chroma: Have the output rgb be biased by the bg chroma.
        _colorspace = fetchChoiceParam(kParamColorspace);
        _outputMode = fetchChoiceParam(kParamOutputMode);

        // finally
        syncPrivateData();
    }


private:
    /** @brief the get RoI action */
    virtual void getRegionsOfInterest(const RegionsOfInterestArguments &args, RegionOfInterestSetter &rois) OVERRIDE FINAL;

    /* Override the render */
    virtual void render(const RenderArguments &args) OVERRIDE FINAL;

    /** @brief the region of definition: Fg's, and with the Composite output, the union of Fg's and Bg's */
    virtual bool getRegionOfDefinition(const RegionOfDefinitionArguments &args, OfxRectD &rod) OVERRIDE FINAL;

    /** @brief get the clip preferences */
    virtual void getClipPreferences(ClipPreferencesSetter &clipPreferences) OVERRIDE FINAL;
    virtual bool isIdentity(const IsIdentityArguments &args, Clip * &identityClip, double &identityTime, int& view, std::string& plane) OVERRIDE FINAL;
    virtual void changedParam(const InstanceChangedArgs &args, const std::string &paramName) OVERRIDE FINAL;

    /** @brief clear a failed render's error: connecting the C or Bg input fixes "... input is required" */
    virtual void changedClip(const InstanceChangedArgs & /*args*/,
                             const std::string & /*clipName*/) OVERRIDE FINAL
    {
        clearPersistentMessage();
    }

    /** @brief The sync private data action, called when the effect needs to sync any private data to persistent parameters */
    virtual void syncPrivateData(void) OVERRIDE FINAL
    {
        updateEnabled();
    }

    /** Override the get frames needed action */
    virtual void getFramesNeeded(const FramesNeededArguments &args, FramesNeededSetter &frames) OVERRIDE FINAL;

    /* set up and run a processor */
    void setupAndProcess(PIKProcessorBase &, const RenderArguments &args);

    void updateEnabled()
    {
        ScreenTypeEnum screenType = (ScreenTypeEnum)_screenType->getValue();
        bool noKey = _noKey->getValue();
        bool lmEnable = _lmEnable->getValue();
        bool llEnable = _llEnable->getValue();
        bool autolevels = _autolevels->getValue();
        const bool rgbal = _rgbal->getValue();
        OutputModeEnum outputMode = (OutputModeEnum)_outputMode->getValue();
        bool doSomething = !(outputMode == eOutputModeSource ||
                             outputMode == eOutputModeSourceAlpha ||
                             outputMode == eOutputModeInsideMask ||
                             outputMode == eOutputModeOutsideMask);

        bool doScreenSubtraction =  (outputMode == eOutputModePremultiplied ||
                                     outputMode == eOutputModeUnpremultiplied ||
                                     outputMode == eOutputModeComposite);

        bool doScreenMatte = (outputMode == eOutputModeScreenMatte ||
                              outputMode == eOutputModeCombinedMatte ||
                              outputMode == eOutputModeStatus ||
                              outputMode == eOutputModeIntermediate ||
                              doScreenSubtraction);

        _screenType->setEnabled(doSomething);
        _color->setEnabled(doSomething && screenType == eScreenTypePick);
        _redWeight->setEnabled(doSomething && doScreenMatte && !noKey);
        _blueGreenWeight->setEnabled(doSomething && doScreenMatte && !noKey);
        _alphaBias->setEnabled( doSomething && (doScreenMatte || doScreenSubtraction) );
        _despillBias->setEnabled( doSomething && doScreenSubtraction && !_despillBiasIsAlphaBias->getValue() );
        _despillBiasIsAlphaBias->setEnabled(doSomething && doScreenSubtraction);
        // Luminance Match and Autolevels change the matte
        _lmEnable->setEnabled(doSomething && doScreenMatte && !noKey);
        _level->setEnabled(doSomething && lmEnable && doScreenMatte && !noKey);
        _llEnable->setEnabled(doSomething && lmEnable && doScreenMatte && !noKey);
        _luma->setEnabled(doSomething && lmEnable && llEnable && doScreenMatte && !noKey);
        _autolevels->setEnabled(doSomething && doScreenMatte && !noKey);
        _yellow->setEnabled(doSomething && autolevels && doScreenMatte && !noKey);
        _cyan->setEnabled(doSomething && autolevels && doScreenMatte && !noKey);
        _magenta->setEnabled(doSomething && autolevels && doScreenMatte && !noKey);
        _ss->setEnabled(doSomething && doScreenSubtraction);
        _clampAlpha->setEnabled(doSomething);
        _rgbal->setEnabled(doSomething);

        _screenReplace->setEnabled(doSomething && doScreenSubtraction);
        ReplaceEnum screenReplace = (ReplaceEnum)_screenReplace->getValue();
        bool hasScreenReplaceColor = (screenReplace == eReplaceSoftColor || screenReplace == eReplaceHardColor);
        _screenReplaceColor->setEnabled(doSomething && doScreenSubtraction && hasScreenReplaceColor);

        _insideReplace->setEnabled(doSomething && doScreenSubtraction);
        ReplaceEnum insideReplace = (ReplaceEnum)_insideReplace->getValue();
        bool hasInsideReplaceColor = (insideReplace == eReplaceSoftColor || insideReplace == eReplaceHardColor);
        _insideReplaceColor->setEnabled(doSomething && doScreenSubtraction && hasInsideReplaceColor);

        _ubl->setEnabled(doSomething && doScreenSubtraction);
        _ubc->setEnabled(doSomething && doScreenSubtraction);
        // the Colorspace gives the luminances of Luminance Match and RGBA Legal, which change the matte
        // (version 2 only: both are ignored in version 1, even if a script sets them)
        const bool lumaChangesMatte = (_majorVersion >= 2) && (lmEnable || rgbal);
        _colorspace->setEnabled( doSomething && ( doScreenSubtraction || (doScreenMatte && !noKey && lumaChangesMatte) ) );
    }

private:
    // do not need to delete these, the ImageEffect is managing them for us
    Clip *_dstClip;
    Clip *_fgClip;
    Clip *_pfgClip;
    Clip *_cClip;
    Clip *_bgClip;
    Clip *_inMaskClip;
    Clip *_outMaskClip;
    ChoiceParam* _screenType; // Screen Type: The type of background screen used for the key.
    RGBParam* _color;
    DoubleParam* _redWeight; // Red Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
    DoubleParam* _blueGreenWeight; // Blue/Green Weight: Determines how the red channel and complement channel (blue for a green screen, green for a blue screen) are weighted in the keying calculation.
    RGBParam* _alphaBias;
    RGBParam* _despillBias;
    BooleanParam* _despillBiasIsAlphaBias;
    BooleanParam* _lmEnable; // Luminance Match Enable: Adds a luminance factor to the color difference algorithm.
    DoubleParam* _level; // Screen Range: Helps retain blacks and shadows.
    DoubleParam* _luma; // Luminance Level: the weight of the screen excess in the Luminance Match luminances.
    BooleanParam* _llEnable; // Luminance Level Enable: Enables the Luminance Level.
    BooleanParam* _autolevels; // Autolevels: Removes hard edges from the matte.
    BooleanParam* _yellow; // Yellow: Override autolevel with yellow component.
    BooleanParam* _cyan; // Cyan: Override autolevel with cyan component.
    BooleanParam* _magenta; // Magenta: Override autolevel with magenta component.
    BooleanParam* _ss; // Screen Subtraction: Have the keyer subtract the foreground or just premult.
    BooleanParam* _clampAlpha; // Clamp: Clamp matte to 0-1.
    BooleanParam* _rgbal; // Legalize rgba relationship.
    DoubleParam* _screenClipMin;
    DoubleParam* _screenClipMax;
    ChoiceParam* _screenReplace;
    RGBParam* _screenReplaceColor;
    ChoiceParam* _sourceAlpha;
    ChoiceParam* _insideReplace;
    RGBParam* _insideReplaceColor;
    BooleanParam* _noKey; // No Key: Apply background luminance and chroma to Fg rgba input - no key is pulled.
    BooleanParam* _ubl; // Use Bg Lum: Have the output rgb be biased by the bg luminance.
    BooleanParam* _ubc; // Use Bg Chroma: Have the output rgb be biased by the bg chroma.
    ChoiceParam* _colorspace;
    ChoiceParam* _outputMode;
    unsigned int _majorVersion;
};


////////////////////////////////////////////////////////////////////////////////
/** @brief render for the filter */

////////////////////////////////////////////////////////////////////////////////
// basic plugin render function, just a skelington to instantiate templates from

/* set up and run a processor */
void
PIKPlugin::setupAndProcess(PIKProcessorBase &processor,
                           const RenderArguments &args)
{
    const double time = args.time;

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

    ScreenTypeEnum screenType = (ScreenTypeEnum)_screenType->getValueAtTime(time);
    OfxRGBColourD color = {0., 0., 1.};
    _color->getValueAtTime(time, color.r, color.g, color.b);
    double redWeight = _redWeight->getValueAtTime(time);
    double blueGreenWeight = _blueGreenWeight->getValueAtTime(time);
    OfxRGBColourD alphaBias = {0.5, 0.5, 0.5};
    _alphaBias->getValueAtTime(time, alphaBias.r, alphaBias.g, alphaBias.b);
    OfxRGBColourD despillBias = {0.5, 0.5, 0.5};
    if ( _despillBiasIsAlphaBias->getValueAtTime(time) ) {
        despillBias = alphaBias;
    } else {
        _despillBias->getValueAtTime(time, despillBias.r, despillBias.g, despillBias.b);
    }
    // Luminance Match (with Luminance Level), Autolevels and RGBA Legal are implemented in version 2
    // (issue #281): hidden and off in version 1, so that old projects render the same
    const bool lmEnable = (_majorVersion >= 2) && _lmEnable->getValueAtTime(time);
    double level = _level->getValueAtTime(time);
    double luma = _luma->getValueAtTime(time);
    const bool llEnable = (_majorVersion >= 2) && _llEnable->getValueAtTime(time);
    const bool autolevels = (_majorVersion >= 2) && _autolevels->getValueAtTime(time);
    const bool rgbal = (_majorVersion >= 2) && _rgbal->getValueAtTime(time);
    bool yellow = _yellow->getValueAtTime(time);
    bool cyan = _cyan->getValueAtTime(time);
    bool magenta = _magenta->getValueAtTime(time);
    bool ss = _ss->getValueAtTime(time);
    bool clampAlpha = _clampAlpha->getValueAtTime(time);
    double screenClipMin = _screenClipMin->getValueAtTime(time);
    double screenClipMax = _screenClipMax->getValueAtTime(time);
    ReplaceEnum screenReplace = (ReplaceEnum)_screenReplace->getValueAtTime(time);
    OfxRGBColourD screenReplaceColor = {0.5, 0.5, 0.5};
    _screenReplaceColor->getValueAtTime(time, screenReplaceColor.r, screenReplaceColor.g, screenReplaceColor.b);
    SourceAlphaEnum sourceAlpha = (SourceAlphaEnum)_sourceAlpha->getValueAtTime(time);
    ReplaceEnum insideReplace = (ReplaceEnum)_insideReplace->getValueAtTime(time);
    OfxRGBColourD insideReplaceColor = {0.5, 0.5, 0.5};
    _insideReplaceColor->getValueAtTime(time, insideReplaceColor.r, insideReplaceColor.g, insideReplaceColor.b);
    bool noKey = _noKey->getValueAtTime(time);
    bool ubl = _ubl->getValueAtTime(time);
    bool ubc = _ubc->getValueAtTime(time);
    ColorspaceEnum colorspace = (ColorspaceEnum)_colorspace->getValueAtTime(time);
    OutputModeEnum outputMode = (OutputModeEnum)_outputMode->getValueAtTime(time);
    bool getfg = false;
    bool getpfg = false; // gets pfg or fg if pfg is not connected
    bool getc = false;
    bool getbg = false;
    bool getinm = false;
    bool getoutm = false;

    switch (outputMode) {
    case eOutputModeSource:
        getpfg = true;
        break;

    case eOutputModeSourceAlpha:
        getpfg = true;
        break;

    case eOutputModeCleanPlate:
        getc = true;
        break;

    case eOutputModeScreenMatte:
        getpfg = true;
        getc = true;
        break;

    case eOutputModeInsideMask:
        getinm = true;
        break;

    case eOutputModeOutsideMask:
        getoutm = true;
        break;

    case eOutputModeCombinedMatte:
        getpfg = true;
        getc = true;
        getinm = true;
        getoutm = true;
        break;

    case eOutputModeStatus:
        getpfg = true;
        getc = true;
        getinm = true;
        getoutm = true;
        break;

    case eOutputModeIntermediate:
        getfg = true;
        getpfg = true;
        getc = true;
        // bg not needed
        getinm = true;
        getoutm = true;
        break;

    case eOutputModePremultiplied:
    case eOutputModeUnpremultiplied:
    case eOutputModeComposite:
        getfg = true;
        getpfg = true;
        getc = true;
        getbg = true;
        getinm = true;
        getoutm = true;
        break;
    } // switch

    bool doSomething = !(outputMode == eOutputModeSource ||
                         outputMode == eOutputModeSourceAlpha ||
                         outputMode == eOutputModeInsideMask ||
                         outputMode == eOutputModeOutsideMask);

    getc = getc && doSomething && (screenType != eScreenTypePick);
    getbg = getbg && ( ubl || ubc || (outputMode == eOutputModeComposite) );

    auto_ptr<const Image> pfg( ( getpfg && !noKey && ( _pfgClip && _pfgClip->isConnected() ) ) ?
                                    _pfgClip->fetchImage(time) : 0 );
    if ( getpfg && !pfg.get() ) {
        getfg = true;
    }
    auto_ptr<const Image> fg( ( getfg && ( _fgClip && _fgClip->isConnected() ) ) ?
                                   _fgClip->fetchImage(time) : 0 );
    auto_ptr<const Image> c( ( getc && ( _cClip && _cClip->isConnected() ) ) ?
                                  _cClip->fetchImage(time) : 0 );
    auto_ptr<const Image> bg( ( getbg && ( _bgClip && _bgClip->isConnected() ) ) ?
                                   _bgClip->fetchImage(time) : 0 );
    auto_ptr<const Image> inMask( ( getinm && ( _inMaskClip && _inMaskClip->isConnected() ) ) ?
                                       _inMaskClip->fetchImage(time) : 0 );
    auto_ptr<const Image> outMask( ( getoutm && ( _outMaskClip && _outMaskClip->isConnected() ) ) ?
                                        _outMaskClip->fetchImage(time) : 0 );
    if ( fg.get() ) {
#     ifndef NDEBUG
        checkBadRenderScaleOrField(fg, args);
#     endif
        BitDepthEnum fgBitDepth      = fg->getPixelDepth();
        //PixelComponentEnum fgComponents = fg->getPixelComponents();
        if (fgBitDepth != dstBitDepth /* || fgComponents != dstComponents*/) { // Keyer outputs RGBA but may have RGB input
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    } else if (getfg) {
        // Nuke sometimes returns NULL when render is interrupted
        throwSuiteStatusException(kOfxStatFailed);
    }

    if ( pfg.get() ) {
#     ifndef NDEBUG
        checkBadRenderScaleOrField(pfg, args);
#     endif
        BitDepthEnum pfgBitDepth      = pfg->getPixelDepth();
        //PixelComponentEnum pfgComponents = pfg->getPixelComponents();
        if (pfgBitDepth != dstBitDepth /* || pfgComponents != dstComponents*/) { // Keyer outputs RGBA but may have RGB input
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    }

    if ( c.get() ) {
#     ifndef NDEBUG
        checkBadRenderScaleOrField(c, args);
#     endif
        BitDepthEnum cBitDepth      = c->getPixelDepth();
        //PixelComponentEnum cComponents = c->getPixelComponents();
        if (cBitDepth != dstBitDepth /* || cComponents != dstComponents*/) { // Keyer outputs RGBA but may have RGB input
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    } else if (getc) {
        if ( (outputMode == eOutputModeCleanPlate) && !( _cClip && _cClip->isConnected() ) ) {
            // the clean plate of a disconnected C is transparent black (issue #328; matches tests/nuke)
            fillBlack( *this, args.renderWindow, args.renderScale, dst.get() );

            return;
        }
        setPersistentMessage(Message::eMessageError, "", "Clean plate (C input) is required but not available or not connected");
        throwSuiteStatusException(kOfxStatFailed);
    }

    if ( bg.get() ) {
#     ifndef NDEBUG
        checkBadRenderScaleOrField(bg, args);
#     endif
        BitDepthEnum srcBitDepth      = bg->getPixelDepth();
        //PixelComponentEnum srcComponents = bg->getPixelComponents();
        if (srcBitDepth != dstBitDepth /* || srcComponents != dstComponents*/) {  // Keyer outputs RGBA but may have RGB input
            throwSuiteStatusException(kOfxStatErrImageFormat);
        }
    } else if (getbg) {
        setPersistentMessage(Message::eMessageError, "", "Backgroung (Bg input) is required but not available or not connected");
        throwSuiteStatusException(kOfxStatFailed);
    }

# ifndef NDEBUG
    if ( inMask.get() ) {
        checkBadRenderScaleOrField(inMask, args);
    }
    if ( outMask.get() ) {
        checkBadRenderScaleOrField(outMask, args);
    }
# endif

    processor.setValues(screenType, color, redWeight, blueGreenWeight, alphaBias, despillBias, lmEnable, level, luma, llEnable, autolevels, yellow, cyan, magenta, ss, clampAlpha,
                        screenClipMin, screenClipMax, screenReplace, screenReplaceColor,
                        sourceAlpha, insideReplace, insideReplaceColor, noKey, ubl, ubc, colorspace, outputMode,
                        /*legacyColorspace=*/_majorVersion < 2);
    processor.setRGBALegal(rgbal);
    processor.setPositiveScreenKey(_majorVersion >= 2);
    processor.setCoverageMasks(_majorVersion >= 2);
    processor.setDstImg( dst.get() );
    processor.setSrcImgs( fg.get(), ( /*!noKey &&*/ !( _pfgClip && _pfgClip->isConnected() ) ) ? fg.get() : pfg.get(), c.get(), bg.get(), inMask.get(), outMask.get() );
    processor.setRenderWindow(args.renderWindow, args.renderScale);

    processor.process();
} // PIKPlugin::setupAndProcess

// the overridden render function
void
PIKPlugin::render(const RenderArguments &args)
{
    // instantiate the render code based on the pixel depth of the dst clip
    BitDepthEnum dstBitDepth    = _dstClip->getPixelDepth();

    assert( kSupportsMultipleClipPARs   || !_fgClip || !_fgClip->isConnected() || _fgClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_fgClip || !_fgClip->isConnected() || _fgClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_pfgClip || !_pfgClip->isConnected() || _pfgClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_pfgClip || !_pfgClip->isConnected() || _pfgClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_cClip || !_cClip->isConnected() || _cClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_cClip || !_cClip->isConnected() || _cClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    assert( kSupportsMultipleClipPARs   || !_bgClip || !_bgClip->isConnected() || _bgClip->getPixelAspectRatio() == _dstClip->getPixelAspectRatio() );
    assert( kSupportsMultipleClipDepths || !_bgClip || !_bgClip->isConnected() || _bgClip->getPixelDepth()       == _dstClip->getPixelDepth() );
    PixelComponentEnum dstComponents  = _dstClip->getPixelComponents();
    if (dstComponents != ePixelComponentRGBA) {
        setPersistentMessage(Message::eMessageError, "", "OFX Host dit not take into account output components");
        throwSuiteStatusException(kOfxStatErrImageFormat);

        return;
    }

    clearPersistentMessage();
    
    switch (dstBitDepth) {
    //case eBitDepthUByte: {
    //    PIKProcessor<unsigned char, 4, 255> fred(*this);
    //    setupAndProcess(fred, args);
    //    break;
    //}
    case eBitDepthUShort: {
        PIKProcessor<unsigned short, 4, 65535> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    case eBitDepthFloat: {
        PIKProcessor<float, 4, 1> fred(*this);
        setupAndProcess(fred, args);
        break;
    }
    default:
        throwSuiteStatusException(kOfxStatErrUnsupported);
    }
}

/** @brief the get RoI action */
void
PIKPlugin::getRegionsOfInterest(const RegionsOfInterestArguments &args,
                                RegionOfInterestSetter &rois)
{
    const double time = args.time;

    // this action does nothing but intersecting the roi with the rod of each input clip,
    // because Nuke forgets to do this and issues an error if one of the input clips is smaller, saying that the input RoI has negative sizes.
    // Maybe this should always be done in libSupport's Private::regionsOfInterestAction before calling getRegionsOfInterest?
    if ( Coords::rectIsEmpty(args.regionOfInterest) ) {
        return;
    }
    const OfxRectD emptyRoD = {0, 0, 1, 1}; // Nuke's reader issues an "out of memory" error when asked for an empty RoD
    std::vector<Clip*> inputClips;
    inputClips.push_back(_fgClip);

    bool noKey = _noKey->getValueAtTime(time);
    if (noKey) {
        rois.setRegionOfInterest(*_pfgClip, emptyRoD);
    } else {
        inputClips.push_back(_pfgClip);
    }
    inputClips.push_back(_cClip);
    bool ubl = _ubl->getValueAtTime(time);
    bool ubc = _ubc->getValueAtTime(time);
    OutputModeEnum outputMode = (OutputModeEnum)_outputMode->getValueAtTime(time);
    if ( !ubl && !ubc && (outputMode != eOutputModeComposite) ) {
        rois.setRegionOfInterest(*_bgClip, emptyRoD);
    } else {
        inputClips.push_back(_bgClip);
    }

    for (std::vector<Clip*>::const_iterator it = inputClips.begin();
         it != inputClips.end();
         ++it) {
        OfxRectD rod = (*it)->getRegionOfDefinition(args.time);
        // intersect the rod with args.regionOfInterest
        if ( Coords::rectIntersection(rod, args.regionOfInterest, &rod) ) {
            rois.setRegionOfInterest(*(*it), rod);
        } else {
            rois.setRegionOfInterest(*(*it), emptyRoD);
        }
    }
}

bool
PIKPlugin::getRegionOfDefinition(const RegionOfDefinitionArguments &args,
                                  OfxRectD &rod)
{
    const double time = args.time;

    // the other outputs keep the default, the region of definition of Fg (the only non-optional input)
    if ( ( (OutputModeEnum)_outputMode->getValueAtTime(time) != eOutputModeComposite ) ||
         !_bgClip || !_bgClip->isConnected() ) {
        return false;
    }
    // Composite is Fg over Bg: it has the samples of both
    Coords::rectBoundingBox(_fgClip->getRegionOfDefinition(time), _bgClip->getRegionOfDefinition(time), &rod);

    return true;
}

/* Override the clip preferences */
void
PIKPlugin::getClipPreferences(ClipPreferencesSetter &clipPreferences)
{
    // set the premultiplication of _dstClip
    OutputModeEnum outputMode = (OutputModeEnum)_outputMode->getValue();
    clipPreferences.setOutputPremultiplication(outputMode == eOutputModeUnpremultiplied ? eImageUnPreMultiplied : eImagePreMultiplied);

    // Output is RGBA. Only the general context may set it: in the filter context, "a plugin cannot
    // change the component type of the Output clip, it will always be the same as the Source clip"
    // (ofxImageEffectContexts.rst, The Filter Context), and Source is RGBA there (see describeInContext).
    // note: the processor handles inputs with different components (an RGB input is opaque)
    if (getContext() == eContextGeneral) {
        clipPreferences.setClipComponents(*_dstClip, ePixelComponentRGBA);
    }
}

bool
PIKPlugin::isIdentity(const IsIdentityArguments &args,
                      Clip * &identityClip,
                      double &identityTime
                      , int& /*view*/, std::string& /*plane*/)
{
    const double time = args.time;
    OutputModeEnum outputModeEnum = (OutputModeEnum)_outputMode->getValueAtTime(time);

    if (outputModeEnum == eOutputModeSource) {
        identityClip = ( _pfgClip && _pfgClip->isConnected() ) ? _pfgClip : _fgClip;
        identityTime = time;

        return true;
    }
    if (outputModeEnum == eOutputModeCleanPlate) {
        ScreenTypeEnum screenType = (ScreenTypeEnum)_screenType->getValueAtTime(time);
        // with C disconnected, render() gives transparent black, instead of passing a disconnected
        // clip through (issue #328)
        if ( (screenType != eScreenTypePick) && _cClip && _cClip->isConnected() ) {
            identityClip = _cClip;
            identityTime = time;

            return true;
        }
    }

    return false;
}

void
PIKPlugin::changedParam(const InstanceChangedArgs & /*args*/,
                        const std::string &paramName)
{
    // clear a failed render's error (the convention of ofxsRenderFailsUnless, SupportExt's ofxsParamHelpers.h)
    clearPersistentMessage();
    //const double time = args.time;

    if ( (paramName == kParamScreenType) ||
         ( paramName == kParamDespillBiasIsAlphaBias) ||
         ( paramName == kParamNoKey) ||
         ( paramName == kParamLMEnable) ||
         ( paramName == kParamLLEnable) ||
         ( paramName == kParamAutolevels) ||
         ( paramName == kParamRGBAL) ||
         ( paramName == kParamScreenReplace) ||
         ( paramName == kParamInsideReplace) ||
         ( paramName == kParamOutputMode) ) {
        updateEnabled();
    }
}

mDeclarePluginFactoryVersioned(PIKPluginFactory, {ofxsThreadSuiteCheck();}, {});
template<unsigned int majorVersion>
void
PIKPluginFactory<majorVersion>::describe(ImageEffectDescriptor &desc)
{
    // basic labels
    desc.setLabel(kPluginName);
    desc.setPluginGrouping(kPluginGrouping);
    desc.setPluginDescription(kPluginDescription);
    if (majorVersion < kPluginVersionMajor) {
        desc.setIsObsolete(true);
    }

    desc.addSupportedContext(eContextFilter);
    desc.addSupportedContext(eContextGeneral);
    //desc.addSupportedBitDepth(eBitDepthUByte);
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
    desc.setChannelSelector(ePixelComponentNone);
#endif
}

void
PIKPlugin::getFramesNeeded(const FramesNeededArguments &args,
                           FramesNeededSetter &frames)
{
    const double time = args.time;
    ScreenTypeEnum screenType = (ScreenTypeEnum)_screenType->getValueAtTime(time);
    bool noKey = _noKey->getValueAtTime(time);
    bool ubl = _ubl->getValueAtTime(time);
    bool ubc = _ubc->getValueAtTime(time);
    OutputModeEnum outputMode = (OutputModeEnum)_outputMode->getValueAtTime(time);
    bool getfg = false;
    bool getpfg = false; // gets pfg or fg if pfg is not connected
    bool getc = false;
    bool getbg = false;
    bool getinm = false;
    bool getoutm = false;

    switch (outputMode) {
    case eOutputModeSource:
        getpfg = true;
        break;

    case eOutputModeSourceAlpha:
        getpfg = true;
        break;

    case eOutputModeCleanPlate:
        getc = true;
        break;

    case eOutputModeScreenMatte:
        getpfg = true;
        getc = true;
        break;

    case eOutputModeInsideMask:
        getinm = true;
        break;

    case eOutputModeOutsideMask:
        getoutm = true;
        break;

    case eOutputModeCombinedMatte:
        getpfg = true;
        getc = true;
        getinm = true;
        getoutm = true;
        break;

    case eOutputModeStatus:
        getpfg = true;
        getc = true;
        getinm = true;
        getoutm = true;
        break;

    case eOutputModeIntermediate:
        getfg = true;
        getpfg = true;
        getc = true;
        // bg not needed
        getinm = true;
        getoutm = true;
        break;

    case eOutputModePremultiplied:
    case eOutputModeUnpremultiplied:
    case eOutputModeComposite:
        getfg = true;
        getpfg = true;
        getc = true;
        getbg = true;
        getinm = true;
        getoutm = true;
        break;
    } // switch
    if (noKey) {
        getpfg = false;
    }
    getc = getc && ( /*!noKey*/true || (outputMode == eOutputModeCleanPlate) ) && screenType != eScreenTypePick;
    getbg = getbg && ( ubl || ubc || (outputMode == eOutputModeComposite) );

    if ( getpfg && !( _pfgClip && _pfgClip->isConnected() ) ) {
        getpfg = false;
        getfg = true;
    }
    OfxRangeD range;
    range.min = range.max = time;
    if (getfg) {
        frames.setFramesNeeded(*_fgClip, range);
    }
    if (getpfg) {
        frames.setFramesNeeded(*_pfgClip, range);
    }
    if (getc) {
        frames.setFramesNeeded(*_cClip, range);
    }
    if (getbg) {
        frames.setFramesNeeded(*_bgClip, range);
    }
    if (getinm) {
        frames.setFramesNeeded(*_inMaskClip, range);
    }
    if (getoutm) {
        frames.setFramesNeeded(*_outMaskClip, range);
    }
} // PIKPlugin::getFramesNeeded

template<unsigned int majorVersion>
void
PIKPluginFactory<majorVersion>::describeInContext(ImageEffectDescriptor &desc,
                                    ContextEnum context)
{
    {
        // The filter context mandates an input clip named Source, and all the other inputs must be
        // optional (they are, except Fg): there, the Fg input is the Source clip, labelled Fg. The
        // general context keeps the Fg clip, so that the existing projects (e.g. Natron's, which uses
        // the general context) still connect it.
        ClipDescriptor* clip;
        if (context == eContextFilter) {
            clip = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
            clip->setLabel(kClipFg);
        } else {
            clip = desc.defineClip(kClipFg);
        }
        clip->setHint(kClipFgHint);
        clip->addSupportedComponent( ePixelComponentRGBA );
        if (context == eContextGeneral) {
            // The Output is RGBA (it holds the matte). In the filter context, "a plugin cannot change
            // the component type of the Output clip, it will always be the same as the Source clip"
            // (ofxImageEffectContexts.rst, The Filter Context): Source is RGBA there, and the host maps
            // an RGB input to RGBA ("it must map the clip to RGBA in a manner that is transparent to
            // the plugin", ofxClipPreferences.rst).
            clip->addSupportedComponent( ePixelComponentRGB );
        }
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(false);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipPFg);
        clip->setHint(kClipPFgHint);
        clip->addSupportedComponent( ePixelComponentRGBA );
        clip->addSupportedComponent( ePixelComponentRGB );
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipC);
        clip->setHint(kClipCHint);
        clip->addSupportedComponent( ePixelComponentRGBA );
        clip->addSupportedComponent( ePixelComponentRGB );
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }
    {
        ClipDescriptor* clip = desc.defineClip(kClipBg);
        clip->setHint(kClipBgHint);
        clip->addSupportedComponent( ePixelComponentRGBA );
        clip->addSupportedComponent( ePixelComponentRGB );
        clip->setTemporalClipAccess(false);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setOptional(true);
    }

    // create the inside mask clip
    {
        ClipDescriptor *clip =  desc.defineClip(kClipInsideMask);
        clip->setHint( (majorVersion >= 2) ? kClipInsideMaskHintV2 : kClipInsideMaskHint );
        clip->addSupportedComponent(ePixelComponentAlpha);
        clip->setTemporalClipAccess(false);
        clip->setOptional(true);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setIsMask(true);
    }
    {
        // outside mask clip (garbage matte)
        ClipDescriptor *clip =  desc.defineClip(kClipOutsidemask);
        clip->setHint( (majorVersion >= 2) ? kClipOutsideMaskHintV2 : kClipOutsideMaskHint );
        clip->addSupportedComponent(ePixelComponentAlpha);
        clip->setTemporalClipAccess(false);
        clip->setOptional(true);
        clip->setSupportsTiles(kSupportsTiles);
        clip->setIsMask(true);
    }

    // create the mandated output clip
    ClipDescriptor *dstClip = desc.defineClip(kOfxImageEffectOutputClipName);

    dstClip->addSupportedComponent(ePixelComponentRGBA);
    dstClip->setSupportsTiles(kSupportsTiles);


    // make some pages and to things in
    PageParamDescriptor *page = desc.definePageParam("Controls");
    GroupParamDescriptor *group = NULL;

    // screenType
    {
        ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamScreenType);
        param->setLabel(kParamScreenTypeLabel);
        param->setHint(kParamScreenTypeHint);
        assert(param->getNOptions() == (int)eScreenTypeGreen);
        param->appendOption(kParamScreenTypeOptionGreen);
        assert(param->getNOptions() == (int)eScreenTypeBlue);
        param->appendOption(kParamScreenTypeOptionBlue);
        assert(param->getNOptions() == (int)eScreenTypePick);
        param->appendOption(kParamScreenTypeOptionPick);
        param->setDefault( (int)kParamScreenTypeDefault );
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        RGBParamDescriptor* param = desc.defineRGBParam(kParamColor);
        param->setLabel(kParamColorLabel);
        param->setHint(kParamColorHint);
        param->setDefault(0., 0., 1.);
        param->setAnimates(true);
        param->setLayoutHint(eLayoutHintDivider);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamNoKey);
        param->setLabel(kParamNoKeyLabel);
        param->setHint(kParamNoKeyHint);
        param->setDefault(kParamNoKeyDefault);
        param->setAnimates(false);
        //param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamRedWeight);
        param->setLabel(kParamRedWeightLabel);
        param->setHint(kParamRedWeightHint);
        param->setDisplayRange(0., 1.);
        param->setDefault(kParamRedWeightDefault);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamBlueGreenWeight);
        param->setLabel(kParamBlueGreenWeightLabel);
        param->setHint(kParamBlueGreenWeightHint);
        param->setDisplayRange(0., 1.);
        param->setDefault(kParamBlueGreenWeightDefault);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    // alpha bias
    {
        RGBParamDescriptor* param = desc.defineRGBParam(kParamAlphaBias);
        param->setLabel(kParamAlphaBiasLabel);
        param->setHint(kParamAlphaBiasHint);
        param->setDefault(0.5, 0.5, 0.5);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    // despill bias
    {
        RGBParamDescriptor* param = desc.defineRGBParam(kParamDespillBias);
        param->setLabel(kParamDespillBiasLabel);
        param->setHint(kParamDespillBiasHint);
        param->setDefault(0.5, 0.5, 0.5);
        param->setAnimates(true);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamDespillBiasIsAlphaBias);
        param->setLabel(kParamDespillBiasIsAlphaBiasLabel);
        param->setHint(kParamDespillBiasIsAlphaBiasHint);
        param->setDefault(true);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintDivider);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamLMEnable);
        param->setLabel(kParamLMEnableLabel);
        param->setHint(kParamLMEnableHint);
        param->setDefault(kParamLMEnableDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamLevel);
        param->setLabel(kParamLevelLabel);
        param->setHint(kParamLevelHint);
        param->setDisplayRange(0., 1.);
        param->setDefault(kParamLevelDefault);
        param->setAnimates(true);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        DoubleParamDescriptor* param = desc.defineDoubleParam(kParamLuma);
        param->setLabel(kParamLumaLabel);
        param->setHint(kParamLumaHint);
        param->setDisplayRange(0., 1.);
        param->setDefault(kParamLumaDefault);
        param->setAnimates(true);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamLLEnable);
        param->setLabel(kParamLLEnableLabel);
        param->setHint(kParamLLEnableHint);
        param->setDefault(kParamLLEnableDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintDivider);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamAutolevels);
        param->setLabel(kParamAutolevelsLabel);
        param->setHint(kParamAutolevelsHint);
        param->setDefault(kParamAutolevelsDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamYellow);
        param->setLabel(kParamYellowLabel);
        param->setHint(kParamYellowHint);
        param->setDefault(kParamYellowDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamCyan);
        param->setLabel(kParamCyanLabel);
        param->setHint(kParamCyanHint);
        param->setDefault(kParamCyanDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamMagenta);
        param->setLabel(kParamMagentaLabel);
        param->setHint(kParamMagentaHint);
        param->setDefault(kParamMagentaDefault);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        } else {
            param->setLayoutHint(eLayoutHintDivider);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamSS);
        param->setLabel(kParamSSLabel);
        param->setHint(kParamSSHint);
        param->setDefault(kParamSSDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamClampAlpha);
        param->setLabel(kParamClampAlphaLabel);
        param->setHint(kParamClampAlphaHint);
        param->setDefault(kParamClampAlphaDefault);
        param->setAnimates(false);
        if (majorVersion >= 2) {
            param->setLayoutHint(eLayoutHintNoNewLine, 1);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamRGBAL);
        param->setLabel(kParamRGBALLabel);
        param->setHint(kParamRGBALHint);
        param->setDefault(majorVersion >= 2 ? kParamRGBALDefault : false);
        param->setAnimates(false);
        if (majorVersion < 2) {
            // not implemented in version 1
            param->setIsSecretAndDisabled(true);
        }
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }

    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupScreenMatte);
        if (group) {
            group->setLabel(kGroupScreenMatteLabel);
            //group->setHint(kGroupScreenMatteHint);
            group->setOpen(false);
            if (page) {
                page->addChild(*group);
            }
        }

        // clip min
        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamScreenClipMin);
            param->setLabel(kParamScreenClipMinLabel);
            param->setHint(kParamScreenClipMinHint);
            param->setDisplayRange(0., 1.);
            param->setDefault(0.);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // clip max
        {
            DoubleParamDescriptor* param = desc.defineDoubleParam(kParamScreenClipMax);
            param->setLabel(kParamScreenClipMaxLabel);
            param->setHint(kParamScreenClipMaxHint);
            param->setDisplayRange(0., 1.);
            param->setDefault(1.);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // screen replace
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamScreenReplace);
            param->setLabel(kParamScreenReplaceLabel);
            param->setHint(kParamScreenReplaceHint);
            assert(param->getNOptions() == (int)eReplaceNone);
            param->appendOption(kParamReplaceOptionNone);
            assert(param->getNOptions() == (int)eReplaceSource);
            if (majorVersion >= 2) {
                param->appendOption(kParamReplaceOptionSourceV2);
            } else {
                param->appendOption(kParamReplaceOptionSource);
            }
            assert(param->getNOptions() == (int)eReplaceHardColor);
            param->appendOption(kParamReplaceOptionHardColor);
            assert(param->getNOptions() == (int)eReplaceSoftColor);
            param->appendOption(kParamReplaceOptionSoftColor);
            param->setDefault( (int)eReplaceSoftColor );
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // screen replace color
        {
            RGBParamDescriptor* param = desc.defineRGBParam(kParamScreenReplaceColor);
            param->setLabel(kParamScreenReplaceColorLabel);
            param->setHint(kParamScreenReplaceColorHint);
            param->setDefault(0.5, 0.5, 0.5);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }

    {
        GroupParamDescriptor* group = desc.defineGroupParam(kGroupInsideMask);
        if (group) {
            group->setLabel(kGroupInsideMaskLabel);
            //group->setHint(kGroupInsideMaskHint);
            group->setOpen(false);
            if (page) {
                page->addChild(*group);
            }
        }

        // source alpha
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamSourceAlpha);
            param->setLabel(kParamSourceAlphaLabel);
            param->setHint(kParamSourceAlphaHint);
            assert(param->getNOptions() == (int)eSourceAlphaIgnore);
            param->appendOption(kParamSourceAlphaOptionIgnore);
            assert(param->getNOptions() == (int)eSourceAlphaAddToInsideMask);
            if (majorVersion >= 2) {
                param->appendOption(kParamSourceAlphaOptionAddToInsideMaskV2);
            } else {
                param->appendOption(kParamSourceAlphaOptionAddToInsideMask);
            }
            //assert(param->getNOptions() == (int)eSourceAlphaNormal);
            //param->appendOption(kParamSourceAlphaOptionNormal, kParamSourceAlphaOptionNormalHint);
            param->setDefault( (int)eSourceAlphaIgnore );
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // inside replace
        {
            ChoiceParamDescriptor* param = desc.defineChoiceParam(kParamInsideReplace);
            param->setLabel(kParamInsideReplaceLabel);
            param->setHint(kParamInsideReplaceHint);
            assert(param->getNOptions() == (int)eReplaceNone);
            param->appendOption(kParamReplaceOptionNone);
            assert(param->getNOptions() == (int)eReplaceSource);
            if (majorVersion >= 2) {
                param->appendOption(kParamReplaceOptionSourceV2);
            } else {
                param->appendOption(kParamReplaceOptionSource);
            }
            assert(param->getNOptions() == (int)eReplaceHardColor);
            param->appendOption(kParamReplaceOptionHardColor);
            assert(param->getNOptions() == (int)eReplaceSoftColor);
            param->appendOption(kParamReplaceOptionSoftColor);
            param->setDefault( (int)eReplaceSoftColor );
            param->setAnimates(false);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
        // inside replace color
        {
            RGBParamDescriptor* param = desc.defineRGBParam(kParamInsideReplaceColor);
            param->setLabel(kParamInsideReplaceColorLabel);
            param->setHint(kParamInsideReplaceColorHint);
            param->setDefault(0.5, 0.5, 0.5);
            param->setAnimates(true);
            if (group) {
                param->setParent(*group);
            }
            if (page) {
                page->addChild(*param);
            }
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamUBL);
        param->setLabel(kParamUBLLabel);
        param->setHint(kParamUBLHint);
        param->setDefault(kParamUBLDefault);
        param->setAnimates(false);
        param->setLayoutHint(eLayoutHintNoNewLine, 1);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        BooleanParamDescriptor* param = desc.defineBooleanParam(kParamUBC);
        param->setLabel(kParamUBCLabel);
        param->setHint(kParamUBCHint);
        param->setDefault(kParamUBCDefault);
        param->setAnimates(false);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamColorspace);
        param->setLabel(kParamColorspaceLabel);
        param->setHint(majorVersion < 2 ? kParamColorspaceHintV1 : kParamColorspaceHint);
        assert(param->getNOptions() == eColorspaceRec709);
        param->appendOption(kParamColorspaceOptionRec709);
        assert(param->getNOptions() == eColorspaceRec2020);
        param->appendOption(kParamColorspaceOptionRec2020);
        assert(param->getNOptions() == eColorspaceACESAP0);
        param->appendOption(kParamColorspaceOptionACESAP0);
        assert(param->getNOptions() == eColorspaceACESAP1);
        param->appendOption(kParamColorspaceOptionACESAP1);
        param->setDefault( (int)eColorspaceRec709 );
        param->setLayoutHint(eLayoutHintDivider);
        param->setAnimates(false);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
    {
        ChoiceParamDescriptor *param = desc.defineChoiceParam(kParamOutputMode);
        param->setLabel(kParamOutputModeLabel);
        param->setHint(kParamOutputModeHint);
        assert(param->getNOptions() == eOutputModeSource);
        param->appendOption(kParamOutputModeOptionSource);
        assert(param->getNOptions() == eOutputModeSourceAlpha);
        param->appendOption(kParamOutputModeOptionSourceAlpha);
        assert(param->getNOptions() == eOutputModeCleanPlate);
        param->appendOption(kParamOutputModeOptionCleanPlate);
        assert(param->getNOptions() == eOutputModeScreenMatte);
        param->appendOption(kParamOutputModeOptionScreenMatte);
        assert(param->getNOptions() == eOutputModeInsideMask);
        param->appendOption(kParamOutputModeOptionInsideMask);
        assert(param->getNOptions() == eOutputModeOutsideMask);
        param->appendOption(kParamOutputModeOptionOutsideMask);
        assert(param->getNOptions() == eOutputModeCombinedMatte);
        param->appendOption(kParamOutputModeOptionCombinedMatte);
        assert(param->getNOptions() == eOutputModeStatus);
        param->appendOption(kParamOutputModeOptionStatus);
        assert(param->getNOptions() == eOutputModeIntermediate);
        param->appendOption(kParamOutputModeOptionIntermediate);
        assert(param->getNOptions() == eOutputModePremultiplied);
        param->appendOption(kParamOutputModeOptionPremultiplied);
        assert(param->getNOptions() == eOutputModeUnpremultiplied);
        param->appendOption(kParamOutputModeOptionUnpremultiplied);
        assert(param->getNOptions() == eOutputModeComposite);
        param->appendOption(kParamOutputModeOptionComposite);
        param->setDefault( (int)eOutputModePremultiplied );
        param->setLayoutHint(eLayoutHintDivider);
        param->setAnimates(false);
        desc.addClipPreferencesSlaveParam(*param);
        if (group) {
            // coverity[dead_error_line]
            param->setParent(*group);
        }
        if (page) {
            page->addChild(*param);
        }
    }
} // PIKPluginFactory::describeInContext

template<unsigned int majorVersion>
ImageEffect*
PIKPluginFactory<majorVersion>::createInstance(OfxImageEffectHandle handle,
                                               ContextEnum /*context*/)
{
    return new PIKPlugin(handle, majorVersion);
}

// Each major version needs its own factory class: FactoryMainEntryHelper stores
// the plugin UID in a static shared by all objects of the same class.
static PIKPluginFactory<kPluginVersionMajor> p(kPluginIdentifier, kPluginVersionMinor);
mRegisterPluginFactoryInstance(p)

// Version 1: the alpha bias, the despill bias and the Soft Color replace colors are always
// normalized using the Rec. 709 luminance (deprecated, kept so that old projects render the same)
static PIKPluginFactory<1> p1(kPluginIdentifier, 1);
mRegisterPluginFactoryInstance(p1)

OFXS_NAMESPACE_ANONYMOUS_EXIT
