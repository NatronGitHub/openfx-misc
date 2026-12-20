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
 * The Rec. 709 luminance weights 0.2125, 0.7154 and 0.0721, shared by Saturation (version 3), ColorCorrect
 * (version 3), Anaglyph (version 1.1) and SoftClip (Preserve Hue and Brightness). They round the ITU-R BT.709 weights (0.2126, 0.7152, 0.0722) differently
 * from luminance() in SupportExt's ofxsLut.h (0.2126729, 0.7151522, 0.0721750), which the older versions use. They
 * may move to ofxsLut.h, next to kParamLuminanceMathOptionRec709, with the next SupportExt change.
 */

#ifndef openfx_misc_Rec709Luminance_h
#define openfx_misc_Rec709Luminance_h

// the Rec. 709 option of the Luminance Math param of the versions that use rec709Luminance()
#define kParamLuminanceMathOptionRec709Weights "Rec. 709", "Use Rec. 709 (0.2125r + 0.7154g + 0.0721b).", "rec709"

// the luminance of linear RGB with the weights 0.2125, 0.7154 and 0.0721 (computed in double for the arithmetic
// types; T may also be a type with the double products and the sum, such as Saturation's MergeLimit)
template<typename T>
inline T
rec709Luminance(const T& r,
                const T& g,
                const T& b)
{
    return 0.2125 * r + 0.7154 * g + 0.0721 * b;
}

#endif // openfx_misc_Rec709Luminance_h
