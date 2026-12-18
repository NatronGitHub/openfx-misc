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
 * MatchGrade's task Match Different Clip (Pitié) (MatchGrade.md, section 12), around pitie.h: the
 * samples and their subset (12.1), the transfer in its working space (12.2 to 12.4), the bake into
 * the stored table and the stored transport (12.5), the exact application (12.6) and the
 * regraining of a frame (12.7).
 */

#ifndef openfx_misc_MatchGradePitie_h
#define openfx_misc_MatchGradePitie_h

#include <cstdint>
#include <functional>
#include <vector>

#include "MatchGradeAnalysis.h"
#include "MatchGradeCore.h"
#ifndef MATCHGRADE_NO_PITIE
#include "pitie.h"
#endif

namespace MatchGrade {

// The analysis parameters of the task (the appendix of MatchGrade.md).
struct PitieSettings
{
    int iterations = 10;
    bool random = false;     // Rotations: Optimised or Random
    std::uint64_t seed = 0;
    double relaxation = 1.;
    int bins = 300;
    bool acescct = true;     // Working Space: ACEScct or Linear
};

enum class PitieStatus
{
    eOK,
    eAborted,
    eInvalid, // parameters that the transfer refuses
};

// The analysis (sections 12.1 to 12.5): the table baked from the transport, with the trust
// threshold 0, every weight 1 and the transport as its tail. An empty Source or Target selection
// gives the identity table and a transport of 0 iterations. log: the pre-LUT of the bake.
// cancel is called during the transfer and the bake with the fraction done (0 to 1); when it
// returns true, the analysis stops and returns eAborted.
PitieStatus analyzePitie(const DifferentSamples& samples, int n, bool log, const PitieSettings& settings,
                         const std::function<bool(double)>& cancel, Analysis* out);

#ifndef MATCHGRADE_NO_PITIE
// The tail of section 12.5 (without its CRC-32, which serialize() appends).
std::vector<unsigned char> encodeTransport(const OFX::Pitie::Transport& transport, OFX::Pitie::SpaceEnum space);
#endif

// A stored transport, ready to apply to each pixel (section 12.6).
class PitieTransport
{
public:
    // Reads the tail of a stored block; false if it is not a well-formed transport.
    bool decode(const std::vector<unsigned char>& tail);

    // y = the transport of x, in linear values: encoded to the working space, moved through every
    // iteration and decoded. A non-finite x gives NaN in all three channels.
    void apply(const double x[3], double y[3]) const;

#ifndef MATCHGRADE_NO_PITIE
    int iterations() const { return static_cast<int>( _transport.steps.size() ); }

private:
    OFX::Pitie::Transport _transport;
    OFX::Pitie::SpaceEnum _space = OFX::Pitie::eSpaceLinear;
#else
    // MATCHGRADE_NO_PITIE (OFX_LICENSE=COMMERCIAL): pitie.h, a port of GPL code, is left out; no
    // transport decodes, so a stored analysis applies its table.
    int iterations() const { return 0; }
#endif
};

// The regraining of a graded frame (section 12.7). source and graded: 3 floats per pixel, rows
// from the top, in linear values; out: the same layout. Smoothness 0 copies graded. Non-finite
// values are taken as 0 by the solve, and a channel whose graded value lies outside [0, 1] (or is
// NaN) keeps its graded value.
PitieStatus regrainFrame(const std::vector<float>& source, const std::vector<float>& graded, int width, int height,
                         double smoothness, const std::function<bool()>& abort, std::vector<float>* out);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradePitie_h
