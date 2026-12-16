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
 * Merge 3's per-pixel formulas (MergeV3::mergePixel()), in a header so that the functional test
 * tests/formulas/functional/infinite_limits.cpp checks them without a host.
 */

#ifndef OFXMISC_MERGEV3_H
#define OFXMISC_MERGEV3_H

#include <cmath>

#include "ofxsMerging.h"
#include "ofxsNonFinite.h" // roundFromDouble

// Merge 3 (issue #277): the operators that differ from SupportExt's (ofxsMerging.h) outside [0, 1], alpha
// values clamped to [0, 1] where they weigh the inputs, and Alpha masking that leaves each input unchanged where
// the other one is transparent. Merge 1 and 2 keep MergeImages2D::mergePixel() unchanged.
// The results match the tests/nuke reference (tests/nuke/cases/Merge.py: the Merge cases, with values from -1 to 3 and
// alphas from -0.5 to 1.44). The reference host's documentation of its Merge node gives the formulas in [0, 1].
// Floating point only (maxValue 1): the processor works in float.
namespace MergeV3 {

using namespace OFX;
using namespace OFX::MergeImages2D;

// The formula of the operators that differ from SupportExt's in Merge 3, or an empty string.
inline const char*
formula(MergingFunctionEnum f)
{
    switch (f) {
    case eMergeColorBurn:

        return "1-(1-B)/max(A,1-B), with B>=0; 0 if A<=0";
    case eMergeColorDodge:

        return "B/max(1-A,B), with A,B>=0; 1 if A>=1";
    case eMergeDivide:

        return "A/B if B>0, otherwise A";
    case eMergeExclusion:

        return "A+B-2AB if A,B>=0, otherwise A+B";
    case eMergeGeometric:

        return "2AB/(A+B) if A,B>0, otherwise 0";
    case eMergeHardLight:

        return "2AB if 2A<1, otherwise 1-2(1-A)(1-B), with A,B>=0, and A,B<=1 in 1-2(1-A)(1-B)";
    case eMergeOverlay:

        return "2AB if 2B<1, otherwise 1-2(1-A)(1-B), with A,B>=0, and A,B<=1 in 1-2(1-A)(1-B)";
    case eMergeScreen:

        return "A+B-AB if 0<A<1 and 0<B<1, otherwise max(A,B)";
    case eMergeSoftLight:

        return "2AB+BB(1-AB) if AB<1, otherwise 2AB, with A,B>=0";
    default:

        return "";
    }
}

// The formulas below compute on T: double, or MergeLimit (ofxsMerging.h), the limit of the formula where every
// infinite input is the same huge value, which mergePixel() takes only where the double formula made a NaN from
// inputs that are not NaN. The comparisons are on the values (mergeLimitValue(): for a MergeLimit, +-inf or its
// finite limit); with T = double, every helper is the expression it replaces.

// M, the huge value that every infinite input is in a MergeLimit (coefficient 1)
inline MergeLimit
hugeM()
{
    return MergeLimit(HUGE_VAL);
}

// A divisor: for a MergeLimit, its leading term (c M if it is infinite, with its coefficient c), since MergeLimit
// divides only by a constant or by one power of M. The divisors of these formulas are at most of degree 1 (an
// input, or a sum or a maximum of inputs, each divided by an alpha at most), so the quotient has the same limit.
inline double
divisor(double v)
{
    return v;
}

inline MergeLimit
divisor(const MergeLimit& v)
{
    if ( !std::isinf( v.value() ) ) {
        return MergeLimit( v.value() );
    }
    const MergeLimit M = hugeM();

    return (v / M).value() * M;
}

// sqrt of a MergeLimit: the square root of its leading term. The only square root is that of A A + B B (Hypot),
// of degree 2 where it is infinite: sqrt(c M^2) = sqrt(c) M.
inline double
sqrtOf(double v)
{
    return std::sqrt(v);
}

inline MergeLimit
sqrtOf(const MergeLimit& v)
{
    if ( !std::isinf( v.value() ) ) {
        return MergeLimit( std::sqrt( v.value() ) );
    }
    const MergeLimit M = hugeM();
    const double c = ( v / (M * M) ).value(); // the coefficient of M^2

    return (c > 0.) ? std::sqrt(c) * M : MergeLimit( v.value() ); // (no infinite term of degree 1 here)
}

// abs of a MergeLimit: the MergeLimit, or its opposite, so that an infinite term keeps its coefficient
inline double
absOf(double v)
{
    return std::abs(v);
}

inline MergeLimit
absOf(const MergeLimit& v)
{
    return ( v.value() < 0. ) ? -1. * v : v;
}

// (std::min)(x, y) and (std::max)(x, y), compared on the values
template <typename T>
T
minOf(const T& x,
      const T& y)
{
    return ( mergeLimitValue(y) < mergeLimitValue(x) ) ? y : x;
}

template <typename T>
T
maxOf(const T& x,
      const T& y)
{
    return ( mergeLimitValue(x) < mergeLimitValue(y) ) ? y : x;
}

template <typename T>
T
positive(const T& v)
{
    return ( mergeLimitValue(v) > 0. ) ? v : T(0.); // NaN gives 0
}

template <typename T>
T
clamp01(const T& v)
{
    return ( mergeLimitValue(v) > 1. ) ? T(1.) : positive(v);
}

// "A+B-AB if 0<A<1 and 0<B<1, otherwise max(A,B)"
template <typename T>
T
screen(const T& A,
       const T& B)
{
    return ( (0. < mergeLimitValue(A) ) && (mergeLimitValue(A) < 1.) && (0. < mergeLimitValue(B) ) && (mergeLimitValue(B) < 1.) ) ? (A + B - A * B) : maxOf(A, B);
}

// The operator f on one channel (Alpha masking off): A and B are the channel values, a and b the alphas
// (in [0, 1]). f is separable (not an HSL mode).
template <MergingFunctionEnum f, typename T>
T
channel(const T& Ain,
        const T& Bin,
        double a,
        double b)
{
    T A = Ain;
    T B = Bin;
    switch (f) {
    case eMergeColorBurn: {
        if (mergeLimitValue(A) <= 0.) {
            return T(0.);
        }
        const T Bp = positive(B);

        return 1. - (1. - Bp) / divisor( maxOf(A, 1. - Bp) ); // the denominator is >= A > 0
    }
    case eMergeColorDodge: {
        if (mergeLimitValue(A) >= 1.) {
            return T(1.);
        }
        const T Bp = positive(B);

        return Bp / divisor( maxOf(1. - positive(A), Bp) ); // the denominator is >= 1 - A > 0
    }
    case eMergeDivide:

        return ( mergeLimitValue(B) > 0. ) ? (A / divisor(B) ) : A;
    case eMergeExclusion:

        return ( (mergeLimitValue(A) >= 0.) && (mergeLimitValue(B) >= 0.) ) ? (A + B - 2. * A * B) : (A + B);
    case eMergeGeometric:

        return ( (mergeLimitValue(A) > 0.) && (mergeLimitValue(B) > 0.) ) ? ( 2. * A * B / divisor(A + B) ) : T(0.);
    case eMergeHardLight:

        return (mergeLimitValue(2. * A) < 1.) ? (2. * positive(A) * positive(B) ) : ( 1. - 2. * ( 1. - minOf( A, T(1.) ) ) * ( 1. - clamp01(B) ) );
    case eMergeOverlay:

        return (mergeLimitValue(2. * B) < 1.) ? (2. * positive(A) * positive(B) ) : ( 1. - 2. * ( 1. - minOf( B, T(1.) ) ) * ( 1. - clamp01(A) ) );
    case eMergeScreen:

        return screen(A, B);
    case eMergeSoftLight: {
        A = positive(A);
        B = positive(B);
        const T AB = A * B;

        return (mergeLimitValue(AB) < 1.) ? (2. * AB + B * B * (1. - AB) ) : (2. * AB);
    }
    default: {
        // the other separable operators are those of SupportExt, on one channel, which keep an infinite input
        // and guard their own NaNs. An operator given its own case above must also have a formula(): Merge's row
        // merge takes SupportExt's for those without one (takesSupportExtChannels())
        const float Af = roundFromDouble<float>( mergeLimitValue(A) );
        const float Bf = roundFromDouble<float>( mergeLimitValue(B) );
        float r = 0.f;
        MergeImages2D::mergePixel<f, float, 1, 1>(false, &Af, static_cast<float>(a), &Bf, static_cast<float>(b), &r);

        return T(r);
    }
    }
} // channel

// The operators whose A and B are made positive in Alpha masking too, as without it.
constexpr bool
masksPositiveInputs(MergingFunctionEnum f)
{
    return (f == eMergeColorBurn) || (f == eMergeColorDodge) || (f == eMergeHardLight) || (f == eMergeOverlay) ||
           (f == eMergeSoftLight);
}

// The blend term T of Alpha masking, on premultiplied colors: the color is A(1-b) + B(1-a) + T, which is A where
// b = 0 and B where a = 0 if T is 0 there, and channel(A, B) where both inputs are opaque. Most terms are
// ab channel(A/a, B/b), written without the division (as in the premultiplied formulas of the SVG Compositing
// Specification). The exceptions, which match the tests/nuke reference, whose masking cases have alphas from 0
// to 1 in both inputs: geometric (unweighted 2AB/(A+B)), from, minus and hypot (ab times the operator on A and B),
// divide (A/B where B > 0, also where b = 0, instead of ab (A/a)/(B/b) = A b^2 / B; Ab elsewhere) and soft-light
// (2AB + (a/b)B^2(1 - AB/a) where AB < a, instead of the AB/(ab) and AB < ab of ab f(A/a, B/b)). a and b are in [0, 1].
template <MergingFunctionEnum f, typename T>
T
maskedTerm(const T& A,
           const T& B,
           double a,
           double b)
{
    const T Ab = A * b;
    const T Ba = B * a;
    switch (f) {
    case eMergeAverage:

        return (Ab + Ba) / 2.;
    case eMergeColorBurn:

        return ( (mergeLimitValue(A) <= 0.) || (mergeLimitValue(Ab + Ba) <= a * b) ) ? T(0.) : ( a * (Ab + Ba - a * b) / divisor(A) );
    case eMergeColorDodge:

        return ( (a > 0.) && (b > 0.) ) ? ( a * b * channel<f>(A / a, B / b, 1., 1.) ) : T(0.);
    case eMergeDifference:

        return absOf(Ab - Ba);
    case eMergeDivide:

        return ( mergeLimitValue(B) > 0. ) ? (A / divisor(B) ) : Ab;
    case eMergeExclusion:

        return ( (mergeLimitValue(A) >= 0.) && (mergeLimitValue(B) >= 0.) ) ? (Ab + Ba - 2. * A * B) : (Ab + Ba);
    case eMergeFrom:

        return a * b * (B - A);
    case eMergeGeometric:

        return channel<f>(A, B, a, b);
    case eMergeHardLight:

        return (mergeLimitValue(2. * A) < a) ? (2. * A * B) : ( a * b - 2. * ( b - minOf( B, T(b) ) ) * ( a - minOf( A, T(a) ) ) );
    case eMergeHypot:

        return a * b * sqrtOf(A * A + B * B);
    case eMergeMax:

        return maxOf(Ab, Ba);
    case eMergeMin:

        return minOf(Ab, Ba);
    case eMergeMinus:

        return a * b * (A - B);
    case eMergeMultiply:

        return ( (mergeLimitValue(A) < 0.) && (mergeLimitValue(B) < 0.) ) ? Ab : (A * B);
    case eMergeOverlay:

        return (mergeLimitValue(2. * B) < b) ? (2. * A * B) : ( a * b - 2. * ( a - minOf( A, T(a) ) ) * ( b - minOf( B, T(b) ) ) );
    case eMergePlus:

        return Ab + Ba;
    case eMergeSoftLight:

        return ( (a > 0.) && (b > 0.) && (mergeLimitValue(A * B) < a) ) ? ( 2. * A * B + (a / b) * B * B * (1. - A * B / a) ) : (2. * A * B);
    default:

        // the operators that are not in the reference host's list (freeze, grain-extract, grain-merge, pinlight,
        // reflect): the general formula of W3C Compositing and Blending Level 1, 0 where an alpha is 0
        return ( (a > 0.) && (b > 0.) ) ? ( a * b * channel<f>(A / a, B / b, 1., 1.) ) : T(0.);
    }
} // maskedTerm

// The color of one channel: the operator, or with Alpha masking A(1-b) + B(1-a) + T (maskedTerm())
template <MergingFunctionEnum f, typename T>
T
color(bool masked,
      const T& Ain,
      const T& Bin,
      double a,
      double b)
{
    if (!masked) {
        return channel<f>(Ain, Bin, a, b);
    }
    T A = Ain;
    T B = Bin;
    if ( masksPositiveInputs(f) ) {
        A = positive(A);
        B = positive(B);
    }

    return A * (1. - b) + B * (1. - a) + maskedTerm<f>(A, B, a, b);
}

// atop, "Ab+B(1-a). Where a,b>=0", on the alpha: the alpha of A is clamped to [0, 1] like a, and b is not,
// so that the output alpha is b
template <typename T>
T
atopAlpha(const T& alphaA,
          const T& bRaw,
          const T& alphaB,
          double a)
{
    return clamp01(alphaA) * bRaw + alphaB * (1. - a);
}

inline float
clampAlpha(float a)
{
    // NaN stays NaN
    return (a < 0.f) ? 0.f : ( (a > 1.f) ? 1.f : a );
}

// Whether mergePixel() applies Alpha masking to operator f on nComponents components
template <MergingFunctionEnum f, int nComponents>
inline bool
alphaMasked(bool doAlphaMasking)
{
    return (nComponents == 4) && doAlphaMasking && isMaskable(f);
}

// Whether mergePixel() of operator f is SupportExt's on every channel with the alphas clamped (clampAlpha()) and
// without Alpha masking: a separable operator that Merge 3 didn't change (no formula(), so channel()'s default
// case), other than atop and matte, whose output alpha it changed, where Alpha masking doesn't apply.
template <MergingFunctionEnum f, int nComponents>
inline bool
takesSupportExtChannels(bool doAlphaMasking)
{
    return isSeparable(f) && (*formula(f) == '\0') && (f != eMergeATop) && (f != eMergeMatte) &&
           !alphaMasked<f, nComponents>(doAlphaMasking);
}

// Merge 3's mergePixel(): A and B have nComponents (at most 4) components, a and b are their alphas.
// - The HSL modes are those of Merge 2 (MergeImages2D::mergePixel()).
// - In the other (separable) operators, the alphas a and b are clamped to [0, 1] where they weigh the inputs
//   (over: "A+B(1-a)" with a = 1.44 gave a negative contribution of B).
// - Alpha masking (RGBA, with a maskable operator): "the input images are unchanged where the other image
//   has zero alpha, and the output alpha is set to a+b-a*b" (the reference host's documentation): the color is
//   A(1-b) + B(1-a) + T (maskedTerm()), and the alpha is a+b-ab in [0, 1], else max(a, b) (as screen), as in
//   matte. Merge 2 only replaced the output alpha.
// - An infinite input (color or alpha) is a valid value, which is kept: each result is computed in double on the
//   inputs as they are, and only where that makes a NaN from inputs that are not NaN (inf - inf, inf * 0,
//   inf / inf) is it the limit of the formula, every infinite input being the same huge value (MergeLimit, as in
//   the SupportExt operators: opposite infinities of the same weight cancel, otherwise the larger weight wins,
//   inf * 0 is 0). A NaN input gives NaN, and a result beyond the float range gives +-inf.
template <MergingFunctionEnum f, int nComponents>
void
mergePixel(bool doAlphaMasking,
           const float *A,
           float a,
           const float *B,
           float b,
           float* dst)
{
    if ( !isSeparable(f) ) {
        MergeImages2D::mergePixel<f, float, nComponents, 1>(doAlphaMasking, A, a, B, b, dst);

        return;
    }
    const float aRaw = a;
    const float bRaw = b;
    a = clampAlpha(aRaw);
    b = clampAlpha(bRaw);
    const bool masked = alphaMasked<f, nComponents>(doAlphaMasking);
    if ( (nComponents == 4) && ( masked || (f == eMergeMatte) ) ) {
        // the alpha of Alpha masking and of matte ("Aa+B(1-a)"): a+b-ab in [0, 1], else max(a, b), which makes
        // no NaN
        dst[3] = mergeDoubleToPIX<float>( screen<double>(aRaw, bRaw) );
    } else if ( (nComponents == 4) && (f == eMergeATop) ) {
        dst[3] = mergeGuarded<float>( mergeDoubleToPIX<float>( atopAlpha<double>(A[3], bRaw, B[3], a) ),
                                      [&] { return atopAlpha<MergeLimit>(A[3], bRaw, B[3], a); }, A[3], bRaw, B[3], a );
    }
    const int maxComp = ( (nComponents == 4) && ( masked || (f == eMergeMatte) || (f == eMergeATop) ) ) ? 3 : nComponents;
    for (int i = 0; i < maxComp; ++i) {
        dst[i] = mergeGuarded<float>( mergeDoubleToPIX<float>( color<f, double>(masked, A[i], B[i], a, b) ),
                                      [&] { return color<f, MergeLimit>(masked, A[i], B[i], a, b); }, A[i], B[i], a, b );
    }
} // mergePixel
} // namespace MergeV3

#endif // OFXMISC_MERGEV3_H
