/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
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
 * MatchGrade's Match Different Clip (Pitié): the regraining (MatchGrade.md, section 12.7), which
 * keeps the graded colours and the Source's gradients by a weighted least-squares solution,
 * coarse to fine on an image pyramid. Independent of OpenFX.
 *
 * A clean-room implementation of the regraining of F. Pitié, A. Kokaram and R. Dahyot ("Towards
 * automated colour grading", CVMP 2005; "Automated colour grading using colour distribution
 * transfer", CVIU 107, 2007, doi:10.1016/j.cviu.2006.11.011, section 4), written from a
 * specification; the authors' MATLAB implementation, https://github.com/frcs/colour-transfer, is
 * the origin of the method and is not used.
 */

#ifndef openfx_misc_MatchGradeRegrain_h
#define openfx_misc_MatchGradeRegrain_h

#include <functional>
#include <vector>

#include "MatchGradeIDT.h"

namespace MatchGrade {

// The regrained frame of section 12.7. source and graded: the Source frame and its graded
// version, 3 floats per pixel, w * h pixels, rows from the top. out receives the regrained frame
// in the same layout. A smoothness of 0 (or less) gives the graded frame unchanged. aborted() is
// checked before each iteration; eAborted leaves out unspecified.
IdtStatus regrainGraded(const std::vector<float>& source, const std::vector<float>& graded, int w, int h,
                        double smoothness, const std::function<bool()>& aborted, std::vector<float>* out);

// The bilinear resize of the regraining's pyramid (section 12.7), for the tests: in holds H rows
// of W pixels of 3 doubles; out receives H2 rows of W2 pixels.
void regrainResize(const std::vector<double>& in, int W, int H, int W2, int H2, std::vector<double>* out);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeRegrain_h
