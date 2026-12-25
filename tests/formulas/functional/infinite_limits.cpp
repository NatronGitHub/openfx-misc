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

// functional_infinite_limits: the per-pixel formulas of Merge 3, Rectangle and Radial (ShapeDraw) and Roto on
// infinite inputs, without a host (hostDemo reads only finite images, and these plug-ins don't unpremultiply, so
// a render can't give them an infinite input), and Merge 3's row merge against its per-pixel formulas.
//
// What it checks:
// - Merge 3 keeps an infinite input, and where its double formula makes a NaN from inputs that are not NaN
//   (inf - inf, inf * 0, inf / inf), gives the limit of the formula where every infinite input is the same huge
//   value M (MergeLimit): with Alpha masking, an infinity divided by an alpha keeps its weight in a divisor
//   (Color Dodge), an absolute value (Difference) and a square root (Hypot); without it, the SupportExt
//   operators (Over, Multiply, Minus); finite inputs give the formula;
// - Merge 3's row merge (MergeV3::mergeRow()) gives the per-pixel results (MergeV3::mergePixel()) for every
//   separable operator, with and without Alpha masking, on RGBA, RGB and Alpha rows of several blocks, into a
//   separate row and in place (into B): exactly on the blocks that hold an infinite, NaN or huge value, and on
//   the others (whose plain formulas are computed in float) within a few ulp of the largest of 1, |A|, |B|, |AB|
//   and the result, with the same NaNs and infinities;
// - Rectangle and Radial: an infinite Source under an opaque shape gives the shape color (not inf * 0 = NaN),
//   is kept where the shape is not opaque, and Premultiply by a zero weight gives 0;
// - Roto's Premultiply: a zero alpha gives 0 for an infinite source, a zero source stays 0 for an infinite
//   alpha, an infinite source is kept (not +-FLT_MAX), and a NaN stays NaN.
// Why: an infinite value is a valid input, which the operator that receives it must not clamp; a NaN is the
// responsibility of the operator that would make it, which gives the limit of its formula
// (https://github.com/NatronGitHub/openfx-misc/issues/601,
// https://github.com/NatronGitHub/openfx-supportext/pull/395).
//
// Prints one line per failed check, and exits with 0 if all passed.

// the preconditions of MergeLimit (asserts in ofxsMerging.h) are checked in every build, Release included
#undef NDEBUG

#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "Merge/MergeV3.h"
#include "Rectangle/ShapeDraw.h"
#include "Roto/RotoPremult.h"

namespace {

int gChecks = 0;
int gFailures = 0;

// v equals expected, or both are NaN
void
check(double v,
      double expected,
      const char* what)
{
    ++gChecks;
    if ( !( (v == expected) || ( std::isnan(v) && std::isnan(expected) ) ) ) {
        ++gFailures;
        std::printf("FAIL: %s (%.9g, expected %.9g)\n", what, v, expected);
    }
}

// |v - expected| <= 1e-6 (a limit computed in double, rounded to float)
void
checkNear(double v,
          double expected,
          const char* what)
{
    ++gChecks;
    if ( !(std::abs(v - expected) <= 1e-6) ) {
        ++gFailures;
        std::printf("FAIL: %s (%.9g, expected %.9g)\n", what, v, expected);
    }
}

const float inf = INFINITY;

// Merge 3 on one RGBA pixel: the red channel of the merge of A (red Ar, alpha a) and B (red Br, alpha b)
template <OFX::MergeImages2D::MergingFunctionEnum f>
float
merge3Red(bool alphaMasking,
          float Ar,
          float a,
          float Br,
          float b)
{
    const float A[4] = { Ar, 0.f, 0.f, a };
    const float B[4] = { Br, 0.f, 0.f, b };
    float dst[4] = { 0.f, 0.f, 0.f, 0.f };
    MergeV3::mergePixel<f, 4>(alphaMasking, A, a, B, b, dst);

    return dst[0];
}

void
checkMerge3()
{
    using namespace OFX::MergeImages2D;
    // Alpha masking: A (1 - b) + B (1 - a) + T, with B (1 - a) = inf * 0 where a = 1
    // Color Dodge, T = ab (A/a)/max(1 - A/a, B/b): (B/b)/(B/b) = 1, so A (1 - b) + ab
    checkNear(merge3Red<eMergeColorDodge>(true, 0.5f, 1.f, inf, 0.5f), 0.75, "Merge 3 Color Dodge masked: A 0.5, B inf, b 0.5");
    checkNear(merge3Red<eMergeColorDodge>(true, 0.2f, 1.f, inf, 0.5f), 0.6, "Merge 3 Color Dodge masked: A 0.2, B inf, b 0.5");
    // Difference, T = |Ab - Ba|: (1 - b) M - M + b M = 0
    checkNear(merge3Red<eMergeDifference>(true, inf, 0.f, -inf, 0.5f), 0., "Merge 3 Difference masked: A inf, a 0, B -inf, b 0.5");
    // Hypot, T = ab sqrt(A^2 + B^2): ((a - b) + sqrt(2) ab) M = 0.012 M
    check(merge3Red<eMergeHypot>(true, inf, 0.3f, -inf, 0.5f), inf, "Merge 3 Hypot masked: A inf, a 0.3, B -inf, b 0.5");
    // Geometric, T = 2AB/(A+B): A (1 - b) = inf * 0 with b = 1, and 2 M B / M = 2B
    checkNear(merge3Red<eMergeGeometric>(true, inf, 1.f, 0.5f, 1.f), 1., "Merge 3 Geometric masked: A inf, B 0.5, opaque");
    // Divide, T = A/B where B > 0: inf/inf = 1 with opaque inputs
    checkNear(merge3Red<eMergeDivide>(true, inf, 1.f, inf, 1.f), 1., "Merge 3 Divide masked: A inf, B inf, opaque");
    // Color Burn, T = a (Ab + Ba - ab)/A: B (1 - a) + a = 0.25 + 0.5 with b = 1
    checkNear(merge3Red<eMergeColorBurn>(true, inf, 0.5f, 0.5f, 1.f), 0.75, "Merge 3 Color Burn masked: A inf, a 0.5, B 0.5, b 1");
    // without Alpha masking: SupportExt's operators
    checkNear(merge3Red<eMergeOver>(false, 0.5f, 1.f, inf, 1.f), 0.5, "Merge 3 Over: opaque A 0.5 over B inf");
    check(merge3Red<eMergeOver>(false, inf, 1.f, 0.5f, 1.f), inf, "Merge 3 Over: A inf over B 0.5");
    check(merge3Red<eMergeMultiply>(false, inf, 1.f, 0.f, 1.f), 0., "Merge 3 Multiply: inf * 0");
    check(merge3Red<eMergeMinus>(false, inf, 1.f, inf, 1.f), 0., "Merge 3 Minus: inf - inf");
    check(merge3Red<eMergePlus>(false, inf, 1.f, 0.5f, 1.f), inf, "Merge 3 Plus: inf + 0.5 stays inf");
    // finite inputs: the formulas
    checkNear(merge3Red<eMergeHypot>(false, 3.f, 1.f, 4.f, 1.f), 5., "Merge 3 Hypot: 3, 4");
    checkNear(merge3Red<eMergeColorDodge>(true, 0.5f, 1.f, 0.25f, 0.5f), 0.75, "Merge 3 Color Dodge masked: A 0.5, B 0.25, b 0.5");
    // a NaN input stays NaN
    check(merge3Red<eMergeDifference>(true, NAN, 1.f, 0.5f, 1.f), NAN, "Merge 3 Difference masked: NaN stays NaN");
}

// The row inputs of checkMerge3Rows(): n pixels of 4 values (A, B) and their alphas (a, b), ordinary values (from
// -1 to 3, alphas from -0.5 to 1.5, with zeros, ones, tiny, large and negative zero values in A, B and b), in the
// block of pixels 64 to 127 also infinite, NaN and huge values (and a tiny alpha, whose quotients overflow), and in
// the block of pixels 128 to 191 pixels whose colors are tiny in A and B, or tiny in one and large in the other
struct Merge3Rows
{
    static constexpr std::size_t n = 200;
    std::vector<float> A, B, a, b;
    std::vector<bool> special; // whether the pixel's block (of 64, as MergeV3::mergeRow()) has a special value
    std::vector<bool> tiny; // whether the pixel's colors are a pair of tinyPairs

    Merge3Rows()
        : A(n * 4), B(n * 4), a(n), b(n), special(n), tiny(n)
    {
        std::uint32_t seed = 725;
        const auto uniform = [&seed](float lo, float hi) {
            seed = seed * 1664525u + 1013904223u;

            return lo + (hi - lo) * static_cast<float>(seed >> 8) / 16777216.f;
        };
        const float ordinary[] = { 0.f, -0.f, 1.f, 0.5f, 1e-30f, 1e17f, -1e17f, 2.f, -1.f };
        const float specials[] = { INFINITY, -INFINITY, NAN, FLT_MAX, -FLT_MAX, 1e30f, 1e-40f };
        for (std::size_t i = 0; i < n; ++i) {
            for (int c = 0; c < 4; ++c) {
                A[i * 4 + c] = uniform(-1.f, 3.f);
                B[i * 4 + c] = uniform(-1.f, 3.f);
            }
            a[i] = uniform(-0.5f, 1.5f);
            b[i] = uniform(-0.5f, 1.5f);
            if (i % 7 == 0) {
                A[i * 4 + i % 4] = ordinary[i % 9];
                b[i] = ordinary[(i / 7) % 9];
            }
            if (i % 7 == 3) {
                B[i * 4 + (i + 1) % 4] = ordinary[(i / 7) % 9];
            }
            special[i] = (i >= 64) && (i < 128);
        }
        // the colors (not the alphas) of every fifth pixel of the third block: products such as 2AB and A A + B B
        // underflow in float where the result doesn't
        const float tinyPairs[][2] = {
            { 1e-30f, 1e-30f }, { 1e-30f, 3e-30f }, { 1e-25f, 1e-30f }, { 1e-20f, 1e-20f }, { 1e-38f, 2e-38f },
            { 1e17f, 1e-30f }, { 1e-30f, 1e17f }, { 1e-30f, 1.f }, { 0.5f, 1e-30f },
        };
        for (std::size_t k = 0; k < 9; ++k) {
            const std::size_t i = 128 + 5 * k;
            for (int c = 0; c < 3; ++c) {
                A[i * 4 + c] = tinyPairs[k][0];
                B[i * 4 + c] = tinyPairs[k][1];
            }
            tiny[i] = true;
        }
        for (std::size_t k = 0; k < 7; ++k) {
            const std::size_t i = 64 + 9 * k;
            A[i * 4 + k % 4] = specials[k];
            B[(i + 4) * 4 + (k + 1) % 4] = specials[(k + 3) % 7];
            a[i + 2] = specials[(k + 5) % 7];
        }
    }
};

// The checks of one operator f on nComponents components (Alpha masking on or off): its row merge, into a separate
// row and in place, against mergePixel() on each pixel. Returns the largest deviation on the ordinary blocks, in
// units of FLT_EPSILON times the largest of 1, |A|, |B|, |AB| and the result.
template <OFX::MergeImages2D::MergingFunctionEnum f, int nComponents>
double
checkMerge3Row(const Merge3Rows& in,
               bool alphaMasking)
{
    const std::size_t n = Merge3Rows::n;
    // the inputs in nComponents components: the first ones of each pixel, the alpha last (as Merge's processor)
    std::vector<float> A(n * nComponents), B(n * nComponents), expected(n * nComponents);
    for (std::size_t i = 0; i < n; ++i) {
        for (int c = 0; c < nComponents; ++c) {
            const int from = (nComponents == 1) ? 3 : c;
            A[i * nComponents + c] = in.A[i * 4 + from];
            B[i * nComponents + c] = in.B[i * 4 + from];
        }
    }
    // the alphas: those of the pixels (RGBA and Alpha, whose only value is the alpha), else (RGB) in.a and in.b
    std::vector<float> a(in.a), b(in.b);
    if (nComponents != 3) {
        for (std::size_t i = 0; i < n; ++i) {
            a[i] = A[i * nComponents + nComponents - 1];
            b[i] = B[i * nComponents + nComponents - 1];
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        MergeV3::mergePixel<f, nComponents>(alphaMasking, &A[i * nComponents], a[i], &B[i * nComponents], b[i],
                                            &expected[i * nComponents]);
    }
    double largest = 0.;
    for (int inPlace = 0; inPlace < 2; ++inPlace) {
        std::vector<float> rowA(a), rowB(b), Bcopy(B), dst(n * nComponents, -12345.f);
        float* out = inPlace ? Bcopy.data() : dst.data();
        MergeV3::mergeRow<f, nComponents>(alphaMasking, A.data(), rowA.data(), Bcopy.data(), rowB.data(), out, n);
        for (std::size_t j = 0; j < n * nComponents; ++j) {
            const std::size_t i = j / nComponents;
            const double e = expected[j];
            const double r = out[j];
            bool ok;
            if ( std::isnan(e) || std::isnan(r) || std::isinf(e) || std::isinf(r) || in.special[i] ) {
                ok = ( std::isnan(e) && std::isnan(r) ) || (e == r);
            } else {
                // relative to the result where the colors are tiny, or tiny and large (Merge3Rows::tiny), with a
                // floor of the smallest subnormal float; else to the largest of 1, the result and the inputs
                const double scale = ( in.tiny[i] && ( (nComponents == 4) || (nComponents == 3) ) && (j % nComponents < 3) ) ?
                                     (std::max)( std::abs(e), (double)FLT_TRUE_MIN / FLT_EPSILON ) :
                                     (std::max)( { 1., std::abs(e), std::abs( (double)A[j] ), std::abs( (double)B[j] ),
                                                   std::abs( (double)A[j] * B[j] ) } );
                const double deviation = std::abs(r - e) / (FLT_EPSILON * scale);
                largest = (std::max)(largest, deviation);
                ok = deviation <= 4.;
            }
            ++gChecks;
            if (!ok) {
                ++gFailures;
                if (gFailures <= 20) {
                    std::printf("FAIL: Merge 3 row, operator %d, %d components, Alpha masking %d, %s: pixel %zu, value %zu:"
                                " %.9g, per pixel %.9g (A %.9g, a %.9g, B %.9g, b %.9g)\n", (int)f, nComponents, (int)alphaMasking,
                                inPlace ? "in place" : "separate", i, j % nComponents, r, e, A[j], a[i], B[j], b[i]);
                }
            }
        }
    }

    return largest;
}

template <int... ops>
void
checkMerge3Rows(std::integer_sequence<int, ops...>)
{
    using namespace OFX::MergeImages2D;
    const Merge3Rows in;
    double largest = 0.;
    const auto checkOp = [&](auto op) {
        constexpr MergingFunctionEnum f = static_cast<MergingFunctionEnum>(decltype(op)::value);
        if constexpr ( (f != eMergeHue) && (f != eMergeSaturation) && (f != eMergeColor) && (f != eMergeLuminosity) ) {
            for (int masking = 0; masking < 2; ++masking) {
                largest = (std::max)( { largest, checkMerge3Row<f, 4>(in, masking), checkMerge3Row<f, 3>(in, masking),
                                        checkMerge3Row<f, 1>(in, masking) } );
            }
        }
    };
    ( checkOp( std::integral_constant<int, ops>() ), ... );
    std::printf("Merge 3 rows: the largest deviation of the plain formulas is %.2f FLT_EPSILON (of the largest of 1, |A|,"
                " |B|, |AB| and the result)\n", largest);
}

void
checkShapeDraw()
{
    using OFX::ShapeDraw::overSource;
    check(overSource(0.25f, inf, 0.f), 0.25, "ShapeDraw over: an opaque shape covers an infinite Source");
    check(overSource(0.25f, -inf, 0.f), 0.25, "ShapeDraw over: an opaque shape covers a -inf Source");
    check(overSource(0.25f, inf, 0.5f), inf, "ShapeDraw over: an infinite Source under a translucent shape");
    check(overSource(0.25f, NAN, 0.f), NAN, "ShapeDraw over: a NaN Source stays NaN");
    check(overSource(0.25f, 2.f, 0.5f), 1.25, "ShapeDraw over: finite values");
    OFX::ShapeDraw::Options options;
    options.premult = true;
    float src[4] = { inf, -inf, 0.5f, 1.f };
    OFX::ShapeDraw::prepareSource<true, true, true, true>(options, 0.f, src);
    check(src[0], 0., "ShapeDraw Premultiply: an infinite Source times a zero weight");
    check(src[1], 0., "ShapeDraw Premultiply: a -inf Source times a zero weight");
    float src2[4] = { inf, 0.5f, 0.5f, 1.f };
    OFX::ShapeDraw::prepareSource<true, true, true, true>(options, 0.5f, src2);
    check(src2[0], inf, "ShapeDraw Premultiply: an infinite Source is kept");
    check(src2[1], 0.25, "ShapeDraw Premultiply: finite values");
}

void
checkRoto()
{
    check(rotoPremultiplied<float, 1>(inf, 0.f), 0., "Roto Premultiply: an infinite source, a zero alpha");
    check(rotoPremultiplied<float, 1>(0.f, inf), 0., "Roto Premultiply: a zero source, an infinite alpha");
    check(rotoPremultiplied<float, 1>(inf, 0.5f), inf, "Roto Premultiply: an infinite source is kept");
    check(rotoPremultiplied<float, 1>(0.5f, inf), inf, "Roto Premultiply: an infinite alpha is kept");
    check(rotoPremultiplied<float, 1>(0.f, NAN), NAN, "Roto Premultiply: a NaN alpha stays NaN");
    check(rotoPremultiplied<float, 1>(NAN, 0.5f), NAN, "Roto Premultiply: a NaN source stays NaN");
    check(rotoPremultiplied<float, 1>(FLT_MAX, 2.f), inf, "Roto Premultiply: beyond the float range");
    check(rotoPremultiplied<float, 1>(2.f, 0.5f), 1., "Roto Premultiply: finite values");
    check(rotoPremultiplied<unsigned char, 255>(255, 255), 255, "Roto Premultiply: 8-bit opaque");
    check(rotoPremultiplied<unsigned char, 255>(200, 0), 0, "Roto Premultiply: 8-bit transparent");
}

} // namespace

int
main()
{
    checkMerge3();
    checkMerge3Rows( std::make_integer_sequence<int, OFX::MergeImages2D::eMergeXOR + 1>() );
    checkShapeDraw();
    checkRoto();
    std::printf("%d checks, %d failed\n", gChecks, gFailures);

    return (gFailures == 0) ? 0 : 1;
}
