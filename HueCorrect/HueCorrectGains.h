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
 * The gains of HueCorrect (versions 1 to 3): the curves' channel suppressions, their channel gains weighted by the
 * saturation, the Saturation curve and Luminance Mix, shared by HueCorrect.cpp and HueCorrect1.cpp.
 */

#ifndef openfx_misc_HueCorrectGains_h
#define openfx_misc_HueCorrectGains_h

#include <algorithm>
#include <cmath>

#include "ofxsLut.h" // OFX::luminance, OFXS_HUE_CIRCLE
#include "ofxsMacros.h" // UNLIKELY, NEVER_INLINE
#include "ofxsNonFinite.h" // MergeLimit, roundFromDouble

namespace OFX {
namespace HueCorrectGains {
// The curve values at the hue of a pixel, used by the gains
struct Curves
{
    double r_sup; // the channel suppressions
    double g_sup;
    double b_sup;
    float sat_thrsh; // the saturation above which the gains apply progressively
    double red; // the channel gains
    double green;
    double blue;
    double lum;
    double sat; // the saturation about the luminance
};

// The settings of the luminance stages
struct Settings
{
    double luminanceMix; // the mix of the input's luminance
    LuminanceMathEnum luminanceMath;
};

// Infinite colours (the NaN rule of ofxsNonFinite.h): an infinite channel is a valid value, and the gains make no NaN
// from values that are not NaN. The stages below are written once for two number types: float, the fast path, whose
// arithmetic (float and double, and where it rounds to float) is the one HueCorrect always had; and MergeLimit, the
// limit path, which runs for every input with an infinite channel, and where the float path made a NaN from finite
// values (a sum that overflowed). The limit path computes the whole pixel operation from the input channels, every
// infinite channel being the same huge value +-M, so that every derived value (the saturation, the luminances) keeps
// its weight of M, and the result is the limit of the pixel's formula as M grows, continuous with the finite colours
// near it. Float can't compute it on an infinite input even where it makes no NaN: every infinite value there is the
// same inf whatever gain it got, so that a luminance or a saturation about it can take the wrong sign.
// leadingTerm and isZero would belong to MergeLimit (ofxsNonFinite.h); they are here until SupportExt has them.

using MergeImages2D::MergeLimit;

// The leading term of x, d M^k, the divisor of the limit path (MergeLimit divides only by a single term); the zero
// MergeLimit if x is 0
inline MergeLimit
leadingTerm(const MergeLimit& x)
{
    const MergeLimit m(HUGE_VAL);
    // x has terms of degree -1 to 2; dividing by M^k makes the coefficient of M^k the constant term
    const double c2 = (x / m / m).value();
    if (c2 != 0.) {
        return c2 * m * m;
    }
    const double c1 = (x / m).value();
    if (c1 != 0.) {
        return c1 * m;
    }
    const double c0 = x.value();
    if (c0 != 0.) {
        return MergeLimit(c0);
    }

    return MergeLimit( (x * m).value() ) / m; // the term of degree -1, or 0
}

// whether x is 0 (every coefficient), tested from the highest degree down, so that no product leaves degree 2
inline bool
isZero(const MergeLimit& x)
{
    const MergeLimit m(HUGE_VAL);

    return ( (x / m / m).value() == 0. ) && ( (x / m).value() == 0. ) && (x.value() == 0.) && ( (x * m).value() == 0. );
}

// whether a divisor is 0 where the division has no meaning: never on float, whose x / 0 is +-inf or NaN, as it always
// was (a NaN goes to the limit path); a zero MergeLimit, which can't be divided by
inline bool
divisorIsZero(float)
{
    return false;
}

inline bool
divisorIsZero(const MergeLimit& x)
{
    return isZero(x);
}

// a / b: on MergeLimit, divided by the leading term of b, which gives the limit of a / b, though not every term of
// lower degree: those change the limits that the gains compute only where a factor's constant term cancels exactly
template <typename A, typename B>
inline auto
div(A a,
    B b)
{
    return a / b;
}

inline MergeLimit
div(const MergeLimit& a,
    const MergeLimit& b)
{
    return a / leadingTerm(b);
}

// x <= y (false if either is NaN)
inline bool
lessEqual(float x,
          float y)
{
    return x <= y;
}

inline bool
lessEqual(const MergeLimit& x,
          const MergeLimit& y)
{
    return !(y < x);
}

// c moved to m + k (c - m) where it is above m (the suppression of a channel above the smaller of the other two)
template <typename T>
inline T
suppress(T c,
         T m,
         double k)
{
    if ( !(m < c) ) {
        return c;
    }

    return T( m + k * (c - m) );
}

// The gains of the curves c on (r, g, b), of saturation s and luminance l_in (the input's): the suppressions, then
// the channel gains and lum, applied progressively above sat_thrsh; then the saturation about the luminance, and a
// mix of the input's luminance.
template <typename T>
inline void
gains(T* r,
      T* g,
      T* b,
      const Curves& c,
      T s,
      T l_in,
      const Settings& settings)
{
    // If r > min(g,b),  r = min(g,b) + r_sup * (r-min(g,b))
    if (c.r_sup != 1.) {
        *r = suppress( *r, (std::min)(*g, *b), c.r_sup );
    }
    if (c.g_sup != 1.) {
        *g = suppress( *g, (std::min)(*r, *b), c.g_sup );
    }
    if (c.b_sup != 1.) {
        *b = suppress( *b, (std::min)(*r, *g), c.b_sup );
    }
    if ( (T(c.sat_thrsh) < s) && !divisorIsZero(s) ) {
        // Get a smooth effect: identity at s=sat_thrsh, full if sat_thrsh = 0
        *r = *r * T( div(c.sat_thrsh * 1. + (s - c.sat_thrsh) * c.red * c.lum, s) ); // red * lum
        *g = *g * T( div(c.sat_thrsh * 1. + (s - c.sat_thrsh) * c.green * c.lum, s) ); // green * lum;
        *b = *b * T( div(c.sat_thrsh * 1. + (s - c.sat_thrsh) * c.blue * c.lum, s) ); // blue * lum;
    } else if (c.sat_thrsh == 0.) {
        // s <= 0 if all the components are negative (s is NaN for a NaN pixel)
        *r = *r * (float)(c.red * c.lum); // red * lum
        *g = *g * (float)(c.green * c.lum); // green * lum;
        *b = *b * (float)(c.blue * c.lum); // blue * lum;
    }
    if (c.sat != 1.) {
        const T r0 = *r, g0 = *g, b0 = *b;
        const T l_sat = luminance(r0, g0, b0, settings.luminanceMath);
        *r = T( (1. - c.sat) * l_sat + c.sat * r0 );
        *g = T( (1. - c.sat) * l_sat + c.sat * g0 );
        *b = T( (1. - c.sat) * l_sat + c.sat * b0 );
    }
    if (settings.luminanceMix > 0.) {
        const T l_out = luminance(*r, *g, *b, settings.luminanceMath);
        if ( lessEqual( l_out, T(0.f) ) ) {
            *r = *g = *b = l_in;
        } else {
            const T f = T( 1 + settings.luminanceMix * (div(l_in, l_out) - 1.) );
            *r = *r * f;
            *g = *g * f;
            *b = *b * f;
        }
    }
}

// The limit path of apply (out of line, off the fast path): the gains computed on MergeLimit from the input colour
// in, rotated to the hue *h1 first if h1 is not null. With an infinite input channel (infiniteInput), every output
// channel is replaced by its limit; otherwise only those that are NaN. Nothing changes if an input channel is NaN.
NEVER_INLINE inline void
gainsLimit(float* r,
           float* g,
           float* b,
           const float (&in)[3],
           const float* h1,
           const Curves& c,
           const Settings& settings,
           bool infiniteInput)
{
    if ( std::isnan(in[0]) || std::isnan(in[1]) || std::isnan(in[2]) ) {
        return;
    }
    MergeLimit rl(in[0]), gl(in[1]), bl(in[2]);
    // the saturation and value of rgb_to_hsv, (max - min) / max, on the channels
    const MergeLimit v = (std::max)( (std::max)(rl, gl), bl );
    const MergeLimit minv = (std::min)( (std::min)(rl, gl), bl );
    const MergeLimit s = isZero(v) ? MergeLimit(0.) : div(v - minv, v);
    const MergeLimit l_in = (settings.luminanceMix > 0.) ? luminance(rl, gl, bl, settings.luminanceMath) : MergeLimit(0.);
    if ( h1 && !isZero(s) ) {
        // the hue rotation, hsv_to_rgb's formulas at the hue *h1 (in [0, 1))
        const float h = *h1 * 6 / OFXS_HUE_CIRCLE;
        const float hfloor = std::floor(h);
        const float f = h - hfloor;
        const MergeLimit p = v * (1 - s);
        const MergeLimit q = v * (1 - s * f);
        const MergeLimit t = v * ( 1 - s * (1 - f) );
        switch ( ( (int)hfloor % 6 + 6 ) % 6 ) {
        case 0: rl = v; gl = t; bl = p; break;
        case 1: rl = q; gl = v; bl = p; break;
        case 2: rl = p; gl = v; bl = t; break;
        case 3: rl = p; gl = q; bl = v; break;
        case 4: rl = t; gl = p; bl = v; break;
        default: rl = v; gl = p; bl = q; break;
        }
    } else if (h1) {
        rl = gl = bl = v; // a grey
    }
    gains(&rl, &gl, &bl, c, s, l_in, settings);
    const auto limit = [infiniteInput](float x, const MergeLimit& y) {
        return (infiniteInput || std::isnan(x)) ? roundFromDouble<float>( y.value() ) : x;
    };
    *r = limit(*r, rl);
    *g = limit(*g, gl);
    *b = limit(*b, bl);
}

// The gains of HueCorrect on (r, g, b), the input colour in after the Hue curve (which rotated it to the hue *h1 if
// h1 is not null), of saturation s and luminance l_in: gains on float, and their limit for an infinite input or where
// they made a NaN.
inline void
apply(float* r,
      float* g,
      float* b,
      const float (&in)[3],
      const float* h1,
      float s,
      float l_in,
      const Curves& c,
      const Settings& settings)
{
    gains(r, g, b, c, s, l_in, settings);
    const bool infiniteInput = std::isinf(in[0]) || std::isinf(in[1]) || std::isinf(in[2]);
    if ( UNLIKELY( infiniteInput || std::isnan(*r + *g + *b) ) ) {
        gainsLimit(r, g, b, in, h1, c, settings, infiniteInput);
    }
}
} // namespace HueCorrectGains
} // namespace OFX

#endif // openfx_misc_HueCorrectGains_h
