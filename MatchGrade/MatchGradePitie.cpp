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
 * Match Different Clip (Pitié) (MatchGradePitie.h); each function names its section of
 * MatchGrade.md.
 */

#include "ofxsMacros.h" // OFXS_PI, before pitie.h, which defines its own only when it is absent
#include "MatchGradePitie.h"

#ifndef MATCHGRADE_NO_PITIE

#include "MatchGradeUtil.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace MatchGrade {

namespace {

using OFX::Pitie::SpaceEnum;
using OFX::Pitie::Step;
using OFX::Pitie::Transport;

// A little-endian reader that fails once past the end.
class Reader
{
public:
    Reader(const unsigned char* p,
           std::size_t size)
        : _p(p), _end(p + size) {}

    bool u32(std::uint32_t* v)
    {
        if (_end - _p < 4) {
            return false;
        }
        *v = getU32(_p);
        _p += 4;

        return true;
    }

    // a finite float64
    bool f64(double* v)
    {
        if (_end - _p < 8) {
            return false;
        }
        *v = getF64(_p);
        _p += 8;

        return std::isfinite(*v);
    }

    bool atEnd() const { return _p == _end; }

private:
    const unsigned char* _p;
    const unsigned char* _end;
};

// The selected colours of one clip, subset (section 12.1) and encoded to the working space.
std::vector<double>
pitieSamples(const std::vector<float>& selected,
             std::uint64_t seed,
             SpaceEnum space)
{
    std::vector<std::size_t> idx;
    OFX::Pitie::subsetIndices(selected.size() / 3, seed, &idx);
    std::vector<double> out(3 * idx.size());
    for (std::size_t i = 0; i < idx.size(); ++i) {
        for (int c = 0; c < 3; ++c) {
            out[3 * i + c] = OFX::Pitie::encode(selected[3 * idx[i] + c], space);
        }
    }

    return out;
}

} // namespace

std::vector<unsigned char>
encodeTransport(const Transport& transport,
                SpaceEnum space)
{
    std::vector<unsigned char> b;
    putU32(&b, (space == OFX::Pitie::eSpaceACEScct) ? 1u : 0u);
    putU32( &b, static_cast<std::uint32_t>( transport.steps.size() ) );
    for (const Step& s : transport.steps) {
        putU32( &b, static_cast<std::uint32_t>(s.nproj) );
        putU32( &b, static_cast<std::uint32_t>(s.bins) );
        putF64(&b, s.relaxation);
        for (int p = 0; p < s.nproj; ++p) {
            for (int k = 0; k < 3; ++k) {
                putF64(&b, s.R[p][k]);
            }
        }
        for (int p = 0; p < s.nproj; ++p) {
            putF64(&b, s.lo[p]);
        }
        for (int p = 0; p < s.nproj; ++p) {
            putF64(&b, s.hi[p]);
        }
        for (double f : s.f) {
            putF64(&b, f);
        }
    }

    return b;
}

bool
PitieTransport::decode(const std::vector<unsigned char>& tail)
{
    _transport.steps.clear();
    Reader r( tail.data(), tail.size() );
    std::uint32_t space = 0, iterations = 0;
    if ( !r.u32(&space) || !r.u32(&iterations) || (space > 1) ) {
        return false;
    }
    _space = space ? OFX::Pitie::eSpaceACEScct : OFX::Pitie::eSpaceLinear;
    Transport t;
    for (std::uint32_t it = 0; it < iterations; ++it) {
        Step s;
        std::uint32_t nproj = 0, bins = 0;
        if ( !r.u32(&nproj) || !r.u32(&bins) || (nproj == 0) || (nproj > OFX::Pitie::kMaxProjections) || (bins < 2) ||
             (bins > (1u << 20)) || !r.f64(&s.relaxation) ) {
            return false;
        }
        s.nproj = static_cast<int>(nproj);
        s.bins = static_cast<int>(bins);
        for (int p = 0; p < s.nproj; ++p) {
            for (int k = 0; k < 3; ++k) {
                if ( !r.f64(&s.R[p][k]) ) {
                    return false;
                }
            }
        }
        for (int p = 0; p < s.nproj; ++p) {
            if ( !r.f64(&s.lo[p]) ) {
                return false;
            }
        }
        for (int p = 0; p < s.nproj; ++p) {
            if ( !r.f64(&s.hi[p]) || !(s.hi[p] > s.lo[p]) ) {
                return false;
            }
        }
        s.f.resize(static_cast<std::size_t>(s.nproj) * s.bins);
        for (double& f : s.f) {
            if ( !r.f64(&f) ) {
                return false;
            }
        }
        // recomputed from the stored values (section 12.5), as idt() computes them
        if ( !OFX::Pitie::pinvRows(s.R, s.nproj, s.Pinv) ) {
            return false;
        }
        s.u.resize(s.f.size());
        for (int p = 0; p < s.nproj; ++p) {
            const double d0 = s.lo[p], d1 = s.hi[p];
            for (int k = 0; k < s.bins; ++k) {
                s.u[static_cast<std::size_t>(p) * s.bins + k] = double(k) / (s.bins - 1) * (d1 - d0) + d0;
            }
        }
        t.steps.push_back( std::move(s) );
    }
    if ( !r.atEnd() ) {
        return false;
    }
    _transport = std::move(t);

    return true;
}

void
PitieTransport::apply(const double x[3],
                      double y[3]) const
{
    if ( !std::isfinite(x[0]) || !std::isfinite(x[1]) || !std::isfinite(x[2]) ) {
        y[0] = y[1] = y[2] = std::numeric_limits<double>::quiet_NaN();

        return;
    }
    for (int c = 0; c < 3; ++c) {
        y[c] = OFX::Pitie::encode(x[c], _space);
    }
    _transport.apply(y);
    for (int c = 0; c < 3; ++c) {
        y[c] = OFX::Pitie::decode(y[c], _space);
    }
}

PitieStatus
analyzePitie(const DifferentSamples& samples,
             int n,
             bool log,
             const PitieSettings& settings,
             const std::function<bool(double)>& cancel,
             Analysis* out)
{
    const SpaceEnum space = settings.acescct ? OFX::Pitie::eSpaceACEScct : OFX::Pitie::eSpaceLinear;
    Analysis a;
    a.n = n;
    a.log = log;
    a.threshold = 0; // the bake replaces the splat and the fill (section 12.5)
    clipDomain(samples.source.domain, log, a.lo, a.hi);

    // the transfer (12.1 to 12.4); an empty selection keeps the identity, 0 iterations
    Transport transport;
    if ( !samples.source.selected.empty() && !samples.target.selected.empty() ) {
        std::vector<double> src = pitieSamples(samples.source.selected, 0, space);
        const std::vector<double> tgt = pitieSamples(samples.target.selected, 1, space);
        OFX::Pitie::Params params;
        params.iterations = settings.iterations;
        params.rotations = settings.random ? OFX::Pitie::eRotationsRandom : OFX::Pitie::eRotationsOptimised;
        params.seed = settings.seed;
        params.relaxation = settings.relaxation;
        params.bins = settings.bins;
        // the progress of the transfer, 0 to 0.9: idt polls before each of the 3 projections of an
        // iteration and every 65536 samples of each clip
        const double polls = std::max(1., 3. * settings.iterations * ( 1. + double( src.size() / 3 + tgt.size() / 3 ) / 65536. ) );
        std::size_t done = 0;
        auto idtCancel = [&]() {
            return cancel( 0.9 * std::min(1., ++done / polls) );
        };
        const OFX::Pitie::StatusEnum st =
            OFX::Pitie::idt(src.data(), NULL, src.size() / 3, tgt.data(), NULL, tgt.size() / 3, params, &transport, idtCancel);
        if (st == OFX::Pitie::eStatusAborted) {
            return PitieStatus::eAborted;
        }
        if (st != OFX::Pitie::eStatusOK) {
            return PitieStatus::eInvalid;
        }
    }

    // the bake (12.5): the node values in linear values, stored in the pre-LUT's units
    const std::size_t nodes = a.nodeCount();
    std::vector<double> baked(3 * nodes);
    // the bake, 0.9 to 1: bakeLut polls once per blue slice
    int slice = 0;
    auto bakeCancel = [&]() {
        return cancel( 0.9 + 0.1 * slice++ / n );
    };
    const OFX::Pitie::StatusEnum st = OFX::Pitie::bakeLut(transport, a.lo, a.hi, n, log, space, baked.data(), bakeCancel);
    if (st == OFX::Pitie::eStatusAborted) {
        return PitieStatus::eAborted;
    }
    if (st != OFX::Pitie::eStatusOK) {
        return PitieStatus::eInvalid;
    }
    a.values.resize(3 * nodes);
    for (std::size_t i = 0; i < 3 * nodes; ++i) {
        a.values[i] = static_cast<float>( log ? cineonCode(baked[i]) : baked[i] );
    }
    a.weights.assign(nodes, 1.f);
    a.transport = encodeTransport(transport, space);
    *out = std::move(a);

    return PitieStatus::eOK;
} // analyzePitie

PitieStatus
regrainFrame(const std::vector<float>& source,
             const std::vector<float>& graded,
             int width,
             int height,
             double smoothness,
             const std::function<bool()>& abort,
             std::vector<float>* out)
{
    const std::size_t count = 3 * static_cast<std::size_t>(width) * height;
    if (smoothness == 0.) {
        // no regraining constraint: the graded frame, unchanged (section 12.7)
        *out = graded;

        return PitieStatus::eOK;
    }
    // sRGB-encoded and clipped to [0, 1], the range of regrain.m's constants; a non-finite value
    // would spread through the solve, so it is taken as 0
    auto encoded = [](float v) {
        return std::isfinite(v) ? OFX::Pitie::srgbEncodeClipped(v) : 0.f;
    };
    std::vector<float> i0(count), ir(count);
    for (std::size_t i = 0; i < count; ++i) {
        i0[i] = encoded(source[i]);
        ir[i] = encoded(graded[i]);
    }
    std::vector<float> j(count);
    const OFX::Pitie::StatusEnum st = OFX::Pitie::regrain(i0.data(), ir.data(), width, height, smoothness, j.data(), abort);
    if (st == OFX::Pitie::eStatusAborted) {
        return PitieStatus::eAborted;
    }
    if (st != OFX::Pitie::eStatusOK) {
        return PitieStatus::eInvalid;
    }
    out->resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const float g = graded[i];
        (*out)[i] = ( (g >= 0.f) && (g <= 1.f) ) ? OFX::Pitie::srgbDecode(j[i]) : g;
    }

    return PitieStatus::eOK;
} // regrainFrame

} // namespace MatchGrade

#else // MATCHGRADE_NO_PITIE

// OFX_LICENSE=COMMERCIAL: pitie.h ports the GPL-2.0 MATLAB code of
// https://github.com/frcs/colour-transfer, so the task is left out of the build; these stubs
// refuse it.
namespace MatchGrade {
bool
PitieTransport::decode(const std::vector<unsigned char>& /*tail*/)
{
    return false;
}

void
PitieTransport::apply(const double x[3],
                      double y[3]) const
{
    y[0] = x[0];
    y[1] = x[1];
    y[2] = x[2];
}

PitieStatus
analyzePitie(const DifferentSamples& /*samples*/,
             int /*n*/,
             bool /*log*/,
             const PitieSettings& /*settings*/,
             const std::function<bool(double)>& /*cancel*/,
             Analysis* /*out*/)
{
    return PitieStatus::eInvalid;
}

PitieStatus
regrainFrame(const std::vector<float>& /*source*/,
             const std::vector<float>& graded,
             int /*width*/,
             int /*height*/,
             double /*smoothness*/,
             const std::function<bool()>& /*abort*/,
             std::vector<float>* out)
{
    *out = graded;

    return PitieStatus::eOK;
}
} // namespace MatchGrade

#endif // MATCHGRADE_NO_PITIE
