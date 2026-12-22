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
 * MatchGrade's Match Different Clip (Pitié) (MatchGrade.md, section 12): the iterative
 * distribution transfer (IDT) of the Source's colours to the Target's, its stored transport, and
 * its bake into the 3D table. Independent of OpenFX.
 *
 * The method is that of F. Pitié, A. Kokaram and R. Dahyot, "N-dimensional probability density
 * function transfer and its application to color transfer" (ICCV 2005,
 * doi:10.1109/ICCV.2005.166) and "Automated colour grading using colour distribution transfer"
 * (Computer Vision and Image Understanding 107, 2007, doi:10.1016/j.cviu.2006.11.011). The
 * authors' MATLAB implementation, https://github.com/frcs/colour-transfer, is the origin of the
 * method and of several of its numerical choices. This file is a clean-room implementation,
 * written from a specification of the task's behaviour; no code is derived from that
 * implementation.
 */

#ifndef openfx_misc_MatchGradeIDT_h
#define openfx_misc_MatchGradeIDT_h

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "MatchGradeAnalysis.h"
#include "MatchGradeCore.h"

namespace MatchGrade {

// The task's analysis parameters (MatchGrade.md, section 12 and the appendix).
struct IdtSettings
{
    int iterations = 10;     // Iterations (Pitié)
    bool random = false;     // Rotations: Random, else Optimised
    std::uint64_t seed = 0;  // Seed, the generator's state for Random
    double relaxation = 1.;  // Relaxation, rho
    int bins = 300;          // Bins, N_b
    bool acescct = true;     // Working Space: ACEScct, else Linear
};

enum class IdtStatus
{
    eOK,
    eAborted, // the callback asked to stop: nothing is stored
    eInvalid, // refused parameters or a singular set of axes
};

// The most axes that one iteration has.
constexpr int kIdtMaxAxes = 6;

// One iteration of the transport (section 12.3): its axes, and the 1D map of each axis. Call
// prepare() once the stored members are set, before move() or map(); IdtMap::append() expects a
// prepared pass.
struct IdtPass
{
    int axes = 0;                     // K_ax, 1 to kIdtMaxAxes
    int bins = 0;                     // N_b
    double relaxation = 1.;           // rho
    double R[kIdtMaxAxes][3] = {};    // the axes, as rows
    double d0[kIdtMaxAxes] = {};      // the range of each axis
    double d1[kIdtMaxAxes] = {};
    std::vector<double> f;            // axes * bins map values, in bin coordinates, axis by axis

    // Derived from the members above by prepare(), never stored.
    std::vector<double> centres;      // axes * bins bin centres, axis by axis
    double Rplus[3][kIdtMaxAxes] = {}; // the least-squares inverse of R

    // Computes centres and Rplus; false if R is singular.
    bool prepare();
    // Moves the working-space colour x by this iteration (in place).
    void move(double x[3]) const;
    // The 1D map g of axis p at the projection v.
    double map(int p, double v) const;
};

// A stored transport: the working space and the iterations. Immutable once decoded; apply() is
// safe to call from several threads.
class IdtMap
{
public:
    // Reads a tail's bytes (without its CRC); false if the tail is refused (section 12.5).
    bool decode(const std::vector<unsigned char>& tail);
    // The tail's bytes, without the CRC that the stored block appends.
    std::vector<unsigned char> encode() const;

    // y = the transport of the linear colour x; NaN in the three channels if x is not finite.
    void apply(const double x[3], double y[3]) const;

    int iterations() const { return static_cast<int>( _passes.size() ); }

    // For the analysis and the tests.
    void reset(bool acescct) { _acescct = acescct; _passes.clear(); }
    void append(IdtPass pass) { _passes.push_back( std::move(pass) ); }

private:
    // The working-space colour w moved through every iteration (in place).
    void moveEncoded(double w[3]) const;

    bool _acescct = true;
    std::vector<IdtPass> _passes;
};

// The analysis of the task (sections 12.1 to 12.5): the transfer from the selected Source samples
// to the selected Target samples, baked into an n^3 table on the Source's domain, with the
// transport as the analysis's tail. cancelled(fraction done) returns true to stop.
IdtStatus analyzeIdt(const DifferentSamples& samples, int n, bool log, const IdtSettings& settings,
                     const std::function<bool(double)>& cancelled, Analysis* out);

// The pieces of the analysis, for the tests.

// The kept indices of a clip of count selected colours (section 12.1), in shuffle order, from the
// generator state.
std::vector<std::size_t> idtSubset(std::size_t count, std::uint64_t state);

// The ACEScct encoding and its decoding (section 12.4).
double idtEncodeACEScct(double x);
double idtDecodeACEScct(double y);

// The axes of iteration k of the Random rotations, iterations 0 to count - 1 (section 12.3):
// 6 x 3 coefficients per iteration, row-major.
std::vector<double> idtRandomAxes(int count, std::uint64_t seed);

// The transfer itself (sections 12.2 and 12.3) on encoded samples, 3 doubles per sample: moves
// source in place and fills map. target is not changed.
IdtStatus idtFit(std::vector<double>* source, const std::vector<double>& target, const IdtSettings& settings,
                 const std::function<bool(double)>& cancelled, IdtMap* map);

// The bake (section 12.5): the n^3 node values of the table on the domain [lo, hi] (in the
// pre-LUT's units), red fastest, as stored (float32 linear values, or Cineon codes if log).
bool idtBake(const IdtMap& map, int n, bool log, const double lo[3], const double hi[3],
             const std::function<bool(double)>& cancelled, std::vector<float>* values);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeIDT_h
