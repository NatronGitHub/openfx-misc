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
 * MatchGrade's Match Different Clip (Pitié): the Optimised rotations (MatchGrade.md, section
 * 12.3), a fixed table of orthonormal bases of the colour space, axes as rows.
 *
 * The 50 bases are the previous implementation's table: the output of a single run of the
 * procedure of the "optimised rotations" of F. Pitié, A. Kokaram and R. Dahyot, "Automated colour
 * grading using colour distribution transfer" (CVIU 107, 2007, doi:10.1016/j.cviu.2006.11.011,
 * section 3.4), kept as data by the maintainer's decision so that analyses keep their results.
 * The paper's Table A.2 is cited for comparison only: its bases 1 to 7 equal these under one
 * signed permutation of the coordinates. The authors' MATLAB implementation,
 * https://github.com/frcs/colour-transfer, is the origin of the method. The code that uses the
 * table is a clean-room implementation, written from a specification; no code is derived from the
 * MATLAB implementation. MatchGradeIDTAxes.cpp is written by MatchGrade/tests/idt_reference.py.
 */

#ifndef openfx_misc_MatchGradeIDTAxes_h
#define openfx_misc_MatchGradeIDTAxes_h

namespace MatchGrade {

// The number of bases: the most iterations that Optimised allows.
constexpr int kIdtOptimisedBases = 50;

// Basis k (iteration k, 0-based): the three axes as rows, R[k][3 * p + c] for axis p, channel c.
// Basis 0 is the identity.
extern const double kIdtOptimisedAxes[kIdtOptimisedBases][9];

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeIDTAxes_h
