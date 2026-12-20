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
 * OFX MatchGrade plugin: small helpers shared by its files: the little-endian byte writers and
 * readers of the stored analysis, of its Pitié tail and of the .csp weights (MatchGrade.md,
 * sections 3, 11 and 12.5), the Keys cubic kernel of the resampling (section 10), and the
 * Rec. 709 luma weights.
 */

#ifndef openfx_misc_MatchGradeUtil_h
#define openfx_misc_MatchGradeUtil_h

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace MatchGrade {

// The Rec. 709 luma of the CDL saturation and of the alignment.
constexpr double kLumaR = 0.2126;
constexpr double kLumaG = 0.7152;
constexpr double kLumaB = 0.0722;

// Little-endian writers and readers, independent of the host's byte order.
inline void
putU32(std::vector<unsigned char>* b,
       std::uint32_t v)
{
    for (int k = 0; k < 4; ++k) {
        b->push_back( static_cast<unsigned char>( (v >> (8 * k) ) & 0xFFu ) );
    }
}

inline void
putU64(std::vector<unsigned char>* b,
       std::uint64_t v)
{
    for (int k = 0; k < 8; ++k) {
        b->push_back( static_cast<unsigned char>( (v >> (8 * k) ) & 0xFFu ) );
    }
}

inline void
putF32(std::vector<unsigned char>* b,
       float f)
{
    std::uint32_t v;
    std::memcpy(&v, &f, sizeof v);
    putU32(b, v);
}

inline void
putF64(std::vector<unsigned char>* b,
       double d)
{
    std::uint64_t v;
    std::memcpy(&v, &d, sizeof v);
    putU64(b, v);
}

inline std::uint32_t
getU32(const unsigned char* p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

inline std::uint64_t
getU64(const unsigned char* p)
{
    return static_cast<std::uint64_t>( getU32(p) ) | (static_cast<std::uint64_t>( getU32(p + 4) ) << 32);
}

inline float
getF32(const unsigned char* p)
{
    const std::uint32_t v = getU32(p);
    float f;
    std::memcpy(&f, &v, sizeof f);

    return f;
}

inline double
getF64(const unsigned char* p)
{
    const std::uint64_t v = getU64(p);
    double d;
    std::memcpy(&d, &v, sizeof d);

    return d;
}

// The Keys cubic convolution kernel, a = -0.5 (MatchGrade.md, the alignment's step 11).
inline double
keys(double x)
{
    const double a = -0.5;
    x = std::fabs(x);
    if (x <= 1.) {
        return ( (a + 2.) * x - (a + 3.) ) * x * x + 1.;
    }
    if (x < 2.) {
        return ( (a * x - 5. * a) * x + 8. * a ) * x - 4. * a;
    }

    return 0.;
}
} // namespace MatchGrade

#endif // openfx_misc_MatchGradeUtil_h
