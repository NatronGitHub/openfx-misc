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
 * Merge 3's formulas, per pixel (MergeV3::mergePixel()) and per row (MergeV3::mergeRow()), in a header so that the
 * functional test tests/formulas/functional/infinite_limits.cpp checks them without a host.
 */

#ifndef OFXMISC_MERGEV3_H
#define OFXMISC_MERGEV3_H

#include <algorithm> // std::min
#include <cassert>
#include <cmath>
#include <cstddef> // std::size_t
#include <type_traits>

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
// finite limit); with T = double, every helper is the expression it replaces. channel() also computes on float,
// the plain formulas of mergeRow() on ordinary inputs (kMergeOrdinaryLimit).

// M, the huge value that every infinite input is in a MergeLimit (coefficient 1)
inline MergeLimit
hugeM()
{
    return MergeLimit(HUGE_VAL);
}

// A divisor: for a MergeLimit, its leading term (MergeLimit::leadingTerm: c M if it is infinite, with its
// coefficient c), since MergeLimit divides only by a single term. The divisors of these formulas are at most of degree
// 1 (an input, or a sum or a maximum of inputs, each divided by an alpha at most), and their limit is positive where
// they divide, so the quotient has the same limit.
inline double
divisor(double v)
{
    return v;
}

inline float
divisor(float v)
{
    return v;
}

inline MergeLimit
divisor(const MergeLimit& v)
{
    return MergeLimit::leadingTerm(v);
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

// The type of the constants and alphas of the formulas on T: float for T = float, so that the formula is computed in
// float, else double (the double and MergeLimit formulas)
template <typename T>
using Unit = std::conditional_t<std::is_same<T, float>::value, float, double>;

// The operator f on one channel (Alpha masking off): A and B are the channel values, a and b the alphas
// (in [0, 1]). f is separable (not an HSL mode). Its constants are written in the unit k (Unit).
template <MergingFunctionEnum f, typename T>
T
channel(const T& Ain,
        const T& Bin,
        double a,
        double b)
{
    T A = Ain;
    T B = Bin;
    const Unit<T> k = 1;
    switch (f) {
    case eMergeColorBurn: {
        if (mergeLimitValue(A) <= 0.) {
            return T(0.);
        }
        const T Bp = positive(B);

        return k - (k - Bp) / divisor( maxOf(A, k - Bp) ); // the denominator is >= A > 0
    }
    case eMergeColorDodge: {
        if (mergeLimitValue(A) >= 1.) {
            return T(1.);
        }
        const T Bp = positive(B);

        return Bp / divisor( maxOf(k - positive(A), Bp) ); // the denominator is >= 1 - A > 0
    }
    case eMergeDivide:

        return ( mergeLimitValue(B) > 0. ) ? (A / divisor(B) ) : A;
    case eMergeExclusion:

        return ( (mergeLimitValue(A) >= 0.) && (mergeLimitValue(B) >= 0.) ) ? (A + B - 2 * k * A * B) : (A + B);
    case eMergeGeometric:
        if ( !( (mergeLimitValue(A) > 0.) && (mergeLimitValue(B) > 0.) ) ) {
            return T(0.);
        }
        if constexpr (std::is_same<T, float>::value) {
            // in float, 2AB underflows where A and B are tiny (both below about 1e-23) but the result, about the
            // smaller of A and B, doesn't: 2 min(A, B) times max(A, B)/(A + B), which is in [1/2, 1]
            return 2 * k * minOf(A, B) * ( maxOf(A, B) / (A + B) );
        } else {
            return 2 * k * A * B / divisor(A + B);
        }
    case eMergeHardLight:

        return (mergeLimitValue(2 * k * A) < 1.) ? (2 * k * positive(A) * positive(B) ) : ( k - 2 * k * ( k - minOf( A, T(1.) ) ) * ( k - clamp01(B) ) );
    case eMergeOverlay:

        return (mergeLimitValue(2 * k * B) < 1.) ? (2 * k * positive(A) * positive(B) ) : ( k - 2 * k * ( k - minOf( B, T(1.) ) ) * ( k - clamp01(A) ) );
    case eMergeScreen:

        return screen(A, B);
    case eMergeSoftLight: {
        A = positive(A);
        B = positive(B);
        const T AB = A * B;

        return (mergeLimitValue(AB) < 1.) ? (2 * k * AB + B * B * (k - AB) ) : (2 * k * AB);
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

// The operators whose blend term in Alpha masking is the general one (maskedTerm()'s default case), SupportExt's
// operator on A/a and B/b: these quotients can be infinite where A, B, a and b are ordinary (kMergeOrdinaryLimit),
// and the operator can then make a NaN, which mergePixel() guards.
constexpr bool
masksWithGeneralTerm(MergingFunctionEnum f)
{
    return (f == eMergeFreeze) || (f == eMergeGrainExtract) || (f == eMergeGrainMerge) || (f == eMergePinLight) ||
           (f == eMergeReflect);
}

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
           Unit<T> a,
           Unit<T> b)
{
    const Unit<T> k = 1;
    const T Ab = A * b;
    const T Ba = B * a;
    switch (f) {
    case eMergeAverage:

        return (Ab + Ba) / (2 * k);
    case eMergeColorBurn:

        return ( (mergeLimitValue(A) <= 0.) || (mergeLimitValue(Ab + Ba) <= a * b) ) ? T(0.) : ( a * (Ab + Ba - a * b) / divisor(A) );
    case eMergeColorDodge:

        return ( (a > 0.) && (b > 0.) ) ? ( a * b * channel<f>(A / a, B / b, 1., 1.) ) : T(0.);
    case eMergeDifference:

        return absOf(Ab - Ba);
    case eMergeDivide:

        return ( mergeLimitValue(B) > 0. ) ? (A / divisor(B) ) : Ab;
    case eMergeExclusion:

        return ( (mergeLimitValue(A) >= 0.) && (mergeLimitValue(B) >= 0.) ) ? (Ab + Ba - 2 * k * A * B) : (Ab + Ba);
    case eMergeFrom:

        return a * b * (B - A);
    case eMergeGeometric:

        return channel<f>(A, B, a, b);
    case eMergeHardLight:

        return (mergeLimitValue(2 * k * A) < a) ? (2 * k * A * B) : ( a * b - 2 * k * ( b - minOf( B, T(b) ) ) * ( a - minOf( A, T(a) ) ) );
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

        return (mergeLimitValue(2 * k * B) < b) ? (2 * k * A * B) : ( a * b - 2 * k * ( a - minOf( A, T(a) ) ) * ( b - minOf( B, T(b) ) ) );
    case eMergePlus:

        return Ab + Ba;
    case eMergeSoftLight:

        return ( (a > 0.) && (b > 0.) && (mergeLimitValue(A * B) < a) ) ? ( 2 * k * A * B + (a / b) * B * B * (k - A * B / a) ) : (2 * k * A * B);
    default:

        // the operators that are not in the reference host's list (masksWithGeneralTerm(): freeze, grain-extract,
        // grain-merge, pinlight, reflect): the general formula of W3C Compositing and Blending Level 1, 0 where an
        // alpha is 0
        return ( (a > 0.) && (b > 0.) ) ? ( a * b * channel<f>(A / a, B / b, 1., 1.) ) : T(0.);
    }
} // maskedTerm

// The color of one channel: the operator, or with Alpha masking A(1-b) + B(1-a) + T (maskedTerm())
template <MergingFunctionEnum f, typename T>
T
color(bool masked,
      const T& Ain,
      const T& Bin,
      Unit<T> a,
      Unit<T> b)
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

    const Unit<T> k = 1;

    return A * (k - b) + B * (k - a) + maskedTerm<f>(A, B, a, b);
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

// The output alpha of atop (atopAlpha()), guarded: alphaA and alphaB are the alpha channels of A and B, bRaw the
// alpha b before clamping and a the clamped alpha of A
inline float
atopAlphaGuarded(float alphaA,
                 float bRaw,
                 float alphaB,
                 float a)
{
    return mergeGuarded<float>( mergeDoubleToPIX<float>( atopAlpha<double>(alphaA, bRaw, alphaB, a) ),
                                [&] { return atopAlpha<MergeLimit>(alphaA, bRaw, alphaB, a); }, alphaA, bRaw, alphaB, a );
}

// The output alpha of Alpha masking and of matte ("Aa+B(1-a)"), from the alphas before clamping: a+b-ab in [0, 1],
// else max(a, b), which makes no NaN
inline float
unionAlpha(float aRaw,
           float bRaw)
{
    return mergeDoubleToPIX<float>( screen<double>(aRaw, bRaw) );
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

// Whether the colour channels of mergePixel() of operator f are SupportExt's with the alphas clamped (clampAlpha())
// and without Alpha masking: a separable operator that Merge 3 didn't change (no formula(), so channel()'s default
// case), where Alpha masking doesn't apply. That includes atop and matte, whose output alpha Merge 3 changed
// (atopAlphaGuarded(), unionAlpha()).
template <MergingFunctionEnum f, int nComponents>
inline bool
takesSupportExtChannels(bool doAlphaMasking)
{
    return isSeparable(f) && (*formula(f) == '\0') && !alphaMasked<f, nComponents>(doAlphaMasking);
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
        dst[3] = unionAlpha(aRaw, bRaw);
    } else if ( (nComponents == 4) && (f == eMergeATop) ) {
        dst[3] = atopAlphaGuarded(A[3], bRaw, B[3], a);
    }
    const int maxComp = ( (nComponents == 4) && ( masked || (f == eMergeMatte) || (f == eMergeATop) ) ) ? 3 : nComponents;
    for (int i = 0; i < maxComp; ++i) {
        dst[i] = mergeGuarded<float>( mergeDoubleToPIX<float>( color<f, double>(masked, A[i], B[i], a, b) ),
                                      [&] { return color<f, MergeLimit>(masked, A[i], B[i], a, b); }, A[i], B[i], a, b );
    }
} // mergePixel

// Whether the formulas of Alpha masking of the maskable operator f, computed in float on ordinary inputs
// (kMergeOrdinaryLimit), are within a few FLT_EPSILON of the double ones (relative to the largest of 1, |A|, |B|, |AB|
// and the result), as their plain formulas (mergeRow()): all but those that divide by an alpha (color-dodge, soft-light
// and masksWithGeneralTerm(), whose quotients can overflow the float range where the double formula doesn't), divide a
// difference that can cancel by an input (color-burn's (Ab + Ba - ab)/A, which then loses all its digits in float), or
// take the square root of a sum of squares (hypot's sqrt(A A + B B), which underflows to 0 in float where A and B are
// tiny but the result isn't).
constexpr bool
masksInFloat(MergingFunctionEnum f)
{
    return (f != eMergeColorBurn) && (f != eMergeColorDodge) && (f != eMergeSoftLight) && (f != eMergeHypot) &&
           !masksWithGeneralTerm(f);
}

// Alpha masking on one RGBA pixel (mergePixel()) of an operator of masksInFloat(), whose inputs are ordinary: its
// formulas in float, without the guard, which can't apply (on ordinary inputs, they make no NaN)
template <MergingFunctionEnum f>
inline void
maskedPixelInFloat(const float *A,
                   float aRaw,
                   const float *B,
                   float bRaw,
                   float* dst)
{
    const float a = clampAlpha(aRaw);
    const float b = clampAlpha(bRaw);
    dst[3] = screen<float>(aRaw, bRaw);
    for (int i = 0; i < 3; ++i) {
        dst[i] = color<f, float>(true, A[i], B[i], a, b);
    }
}

// Merge 3's merge of a row of n pixels, for a separable operator f: mergePixel() on each pixel. A, B, dst: n pixels
// of nComponents values, dst may be B; a, b: their n alphas, which it may clamp to [0, 1].
// As SupportExt's row merge (MergeImages2D::mergePixels()), it works on blocks of kBlock pixels, so that the compiler
// can vectorize the formulas, and a block whose inputs are all ordinary (kMergeOrdinaryLimit) takes the plain formulas,
// in float (as SupportExt's, issue #441), within a few FLT_EPSILON of mergePixel()'s double formulas, relative to the
// largest of 1, |A|, |B|, |AB| and the result (checkMerge3Row() in tests/formulas/functional/infinite_limits.cpp): on
// ordinary inputs, their products (such as 2AB and B B) stay below 2e36, far inside the float range, and they divide
// only by an input or a sum of inputs (without Alpha masking; with it, masksInFloat()), so that the float formula
// overflows only where the double one is beyond the float range too, and makes no NaN:
// - Merge 3's own formulas (formula()) without Alpha masking: channel() on every value of such a block;
// - Alpha masking: maskedPixelInFloat() on every pixel of such a block, for the operators of masksInFloat();
// - on the other blocks, and for the other operators with Alpha masking, mergePixel();
// - the other operators: SupportExt's row merge on the clamped alphas, without Alpha masking; then atop and matte
//   replace the output alpha by theirs (atopAlphaGuarded(), unionAlpha()), computed before, since dst may be B
//   (atop's without its guard, and where that is a NaN, guarded).
template <MergingFunctionEnum f, int nComponents>
void
mergeRow(bool doAlphaMasking,
         const float *A,
         float *a,
         const float *B,
         float *b,
         float* dst,
         std::size_t n)
{
    assert( isSeparable(f) );
    constexpr std::size_t kBlock = 64; // as MergeImages2D::mergePixels()
    if ( !takesSupportExtChannels<f, nComponents>(doAlphaMasking) ) {
        // Alpha masking implies 4 components (alphaMasked())
        constexpr bool kMaskedInFloat = (nComponents == 4) && masksInFloat(f);
        const bool masked = alphaMasked<f, nComponents>(doAlphaMasking);
        const bool plain = !masked || kMaskedInFloat;
        const auto perPixel = [&](std::size_t first, std::size_t end) {
            for (std::size_t i = first; i < end; ++i) {
                mergePixel<f, nComponents>(doAlphaMasking, A + i * nComponents, a[i], B + i * nComponents, b[i],
                                           dst + i * nComponents);
            }
        };
        for (std::size_t first = 0; first < n; first += kBlock) {
            const std::size_t end = (std::min)(n, first + kBlock);
            const std::size_t m = end - first;
            bool ordinary = plain;
            if (ordinary) {
                ordinary = mergeAreOrdinary(A + first * nComponents, m * nComponents);
                ordinary &= mergeAreOrdinary(B + first * nComponents, m * nComponents);
                ordinary &= mergeAreOrdinary(a + first, m);
                ordinary &= mergeAreOrdinary(b + first, m);
            }
            if (!ordinary) {
                perPixel(first, end);
            } else if (masked) {
                if constexpr (kMaskedInFloat) {
                    for (std::size_t i = first; i < end; ++i) {
                        maskedPixelInFloat<f>(A + i * 4, a[i], B + i * 4, b[i], dst + i * 4);
                    }
                } else {
                    perPixel(first, end); // not reached: ordinary implies plain
                }
            } else {
                // without Alpha masking, Merge 3's own formulas are the same formula of A and B on every channel
                // (channel(), which doesn't read the alphas then): one loop over the values, which vectorizes better
                // than a loop over the pixels
                for (std::size_t j = first * nComponents; j < end * nComponents; ++j) {
                    dst[j] = channel<f, float>(A[j], B[j], 1., 1.);
                }
            }
        }

        return;
    }
    if constexpr ( (nComponents == 4) && ( (f == eMergeATop) || (f == eMergeMatte) ) ) {
        float alpha[kBlock];
        for (std::size_t first = 0; first < n; first += kBlock) {
            const std::size_t end = (std::min)(n, first + kBlock);
            for (std::size_t i = first; i < end; ++i) {
                alpha[i - first] = (f == eMergeMatte) ? unionAlpha(a[i], b[i]) :
                                   mergeDoubleToPIX<float>( atopAlpha<double>( A[i * 4 + 3], b[i], B[i * 4 + 3], clampAlpha(a[i]) ) );
            }
            // atop: a NaN may have been made by the formula (atopAlphaGuarded())
            if ( (f == eMergeATop) && ( mergeLargestMagnitudeBits(alpha, end - first) > 0x7f800000u ) ) {
                for (std::size_t i = first; i < end; ++i) {
                    if ( std::isnan(alpha[i - first]) ) {
                        alpha[i - first] = atopAlphaGuarded( A[i * 4 + 3], b[i], B[i * 4 + 3], clampAlpha(a[i]) );
                    }
                }
            }
            for (std::size_t i = first; i < end; ++i) {
                a[i] = clampAlpha(a[i]);
                b[i] = clampAlpha(b[i]);
            }
            MergeImages2D::mergePixels<f, float, 4, 1>(false, A + first * 4, a + first, B + first * 4, b + first,
                                                        dst + first * 4, end - first);
            for (std::size_t i = first; i < end; ++i) {
                dst[i * 4 + 3] = alpha[i - first];
            }
        }
    } else {
        for (std::size_t i = 0; i < n; ++i) {
            a[i] = clampAlpha(a[i]);
            b[i] = clampAlpha(b[i]);
        }
        MergeImages2D::mergePixels<f, float, nComponents, 1>(false, A, a, B, b, dst, n);
    }
} // mergeRow
} // namespace MergeV3

#endif // OFXMISC_MERGEV3_H
