/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2018-2026 The Natron Developers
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
 * OFX MatchGrade plugin: the bases E_1 to E_60 of Match Different Clip.
 * See MatchGrade.md, section 6.4. Each entry is one iteration k = 1 .. 60:
 * the angles theta = (pi/4) u about z, x and y, E_k's matrix being the rows
 * of R = Rz(theta_z) Rx(theta_x) Ry(theta_y), row r of R stored as row
 * perm[r] of E_k. Data fitted to the reference implementation's tables,
 * not derived from a formula.
 */

#ifndef openfx_misc_MatchGradeBases_h
#define openfx_misc_MatchGradeBases_h

namespace MatchGrade {

struct Basis
{
    double uz, ux, uy; // angles, in units of pi/4
    int perm[3];       // row r of R is row perm[r] of E_k
};

static const int kBasisCount = 60;
static const Basis kBases[kBasisCount] = {
    { 0.000000, 0.000000, 0.000000, { 0, 1, 2 } }, // E_1
    { 0.006712, 0.018715, 0.665028, { 0, 1, 2 } }, // E_2
    { 0.676664, 0.358348, 0.892004, { 2, 0, 1 } }, // E_3
    { 0.106380, 0.371634, 0.441214, { 1, 2, 0 } }, // E_4
    { 0.429602, 0.070305, 0.095192, { 1, 0, 2 } }, // E_5
    { 0.375906, 0.020878, 0.703997, { 1, 0, 2 } }, // E_6
    { 0.009112, 0.277145, 0.450975, { 1, 2, 0 } }, // E_7
    { 0.952120, 0.368590, 0.715128, { 1, 0, 2 } }, // E_8
    { 0.346313, 0.931712, 0.068583, { 1, 0, 2 } }, // E_9
    { 0.285779, 0.705524, 0.536412, { 0, 2, 1 } }, // E_10
    { 0.066364, 0.029032, 0.384214, { 1, 0, 2 } }, // E_11
    { 0.872931, 0.974298, 0.990610, { 2, 1, 0 } }, // E_12
    { 0.579356, 0.789365, 0.486462, { 1, 2, 0 } }, // E_13
    { 0.699352, 0.371707, 0.368766, { 0, 1, 2 } }, // E_14
    { 0.917410, 0.678373, 0.171926, { 0, 2, 1 } }, // E_15
    { 0.432882, 0.682649, 0.902594, { 2, 0, 1 } }, // E_16
    { 0.301645, 0.022680, 0.821970, { 1, 0, 2 } }, // E_17
    { 0.364607, 0.381192, 0.921548, { 2, 0, 1 } }, // E_18
    { 0.472358, 0.528278, 0.914663, { 0, 1, 2 } }, // E_19
    { 0.155368, 0.383511, 0.832456, { 2, 0, 1 } }, // E_20
    { 0.790674, 0.465542, 0.417418, { 0, 1, 2 } }, // E_21
    { 0.229724, 0.730921, 0.859020, { 1, 2, 0 } }, // E_22
    { 0.033409, 0.624535, 0.810147, { 1, 2, 0 } }, // E_23
    { 0.046638, 0.819373, 0.411965, { 1, 0, 2 } }, // E_24
    { 0.971650, 0.977751, 0.951806, { 2, 1, 0 } }, // E_25
    { 0.985388, 0.527319, 0.363417, { 0, 1, 2 } }, // E_26
    { 0.732112, 0.220228, 0.641441, { 2, 0, 1 } }, // E_27
    { 0.107414, 0.066253, 0.968282, { 2, 0, 1 } }, // E_28
    { 0.839728, 0.886069, 0.968938, { 1, 0, 2 } }, // E_29
    { 0.567646, 0.496927, 0.580532, { 0, 1, 2 } }, // E_30
    { 0.076505, 0.338733, 0.358878, { 1, 0, 2 } }, // E_31
    { 0.828727, 0.100300, 0.095603, { 0, 1, 2 } }, // E_32
    { 0.018087, 0.496925, 0.394432, { 1, 0, 2 } }, // E_33
    { 0.637161, 0.439541, 0.169395, { 0, 1, 2 } }, // E_34
    { 0.419141, 0.224925, 0.455363, { 2, 0, 1 } }, // E_35
    { 0.677463, 0.218834, 0.121287, { 2, 0, 1 } }, // E_36
    { 0.231789, 0.598523, 0.991542, { 2, 0, 1 } }, // E_37
    { 0.080758, 0.811783, 0.733591, { 2, 0, 1 } }, // E_38
    { 0.490120, 0.836923, 0.590696, { 1, 2, 0 } }, // E_39
    { 0.601767, 0.611272, 0.592970, { 0, 2, 1 } }, // E_40
    { 0.820726, 0.989805, 0.868313, { 2, 0, 1 } }, // E_41
    { 0.551387, 0.138642, 0.389890, { 2, 0, 1 } }, // E_42
    { 0.863565, 0.397857, 0.998914, { 2, 0, 1 } }, // E_43
    { 0.538303, 0.808468, 0.796275, { 0, 1, 2 } }, // E_44
    { 0.246889, 0.909305, 0.042275, { 1, 0, 2 } }, // E_45
    { 0.893467, 0.570495, 0.223795, { 0, 1, 2 } }, // E_46
    { 0.486238, 0.842591, 0.033742, { 1, 0, 2 } }, // E_47
    { 0.901595, 0.201180, 0.248536, { 0, 1, 2 } }, // E_48
    { 0.553463, 0.625574, 0.841113, { 2, 0, 1 } }, // E_49
    { 0.725619, 0.382219, 0.812902, { 2, 0, 1 } }, // E_50
    { 0.162645, 0.347928, 0.666102, { 1, 2, 0 } }, // E_51
    { 0.107830, 0.542126, 0.212301, { 2, 0, 1 } }, // E_52
    { 0.901830, 0.873600, 0.462561, { 1, 0, 2 } }, // E_53
    { 0.861534, 0.427513, 0.727934, { 1, 0, 2 } }, // E_54
    { 0.031803, 0.841807, 0.964938, { 1, 2, 0 } }, // E_55
    { 0.033863, 0.444040, 0.174271, { 1, 2, 0 } }, // E_56
    { 0.073183, 0.356795, 0.498078, { 1, 2, 0 } }, // E_57
    { 0.888893, 0.689816, 0.021249, { 2, 1, 0 } }, // E_58
    { 0.129259, 0.455034, 0.604727, { 1, 2, 0 } }, // E_59
    { 0.562964, 0.864575, 0.370579, { 0, 1, 2 } }, // E_60
};

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeBases_h
