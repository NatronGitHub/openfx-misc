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
 * Merge's conversion of an input pixel to the Output's components (pixelInComponents()), shared with AddMix.
 */

#ifndef OFXMISC_MERGEPIXELINCOMPONENTS_H
#define OFXMISC_MERGEPIXELINCOMPONENTS_H

// Return the input pixel srcPix, which has srcNComponents components, in the Output's components
// (nComponents): srcPix itself if they are the same, else its conversion, written to buf. An input image
// may have other components than the Output image (each image has its own kOfxImageEffectPropComponents,
// "the current component type in a clip or image (after any mapping)", ofxImageEffect.h): from a host that
// keeps an RGBA Output when Merge requests Alpha, or that doesn't remap an input (README-hosts.txt, issue
// #487). Before, the render failed (kOfxStatErrImageFormat).
// An Alpha pixel is (0, 0, 0, a), as in SupportExt's ofxsUnPremult; RGB and XY pixels are opaque; an
// Alpha Output gets the alpha.
template <class PIX, int nComponents, int maxValue>
const PIX*
pixelInComponents(const PIX* srcPix,
                  int srcNComponents,
                  PIX (&buf)[nComponents])
{
    if ( !srcPix || (srcNComponents == nComponents) ) {
        return srcPix;
    }
    for (int c = 0; c < nComponents; ++c) {
        const int k = (nComponents == 1) ? 3 : c; // the RGBA channel of component c
        if (srcNComponents == 4) {
            buf[c] = srcPix[k];
        } else if (k == 3) {
            buf[c] = (srcNComponents == 1) ? srcPix[0] : PIX(maxValue);
        } else {
            buf[c] = ( (srcNComponents > 1) && (k < srcNComponents) ) ? srcPix[k] : PIX(0);
        }
    }

    return buf;
}

#endif // OFXMISC_MERGEPIXELINCOMPONENTS_H
