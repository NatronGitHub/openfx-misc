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

// functional_godrays_gpu_kernels: the GPU kernels of GodRays 2 (GodRays/GodRaysKernels.h), built as C++
// (SupportExt/ofxsGPUReference.h) and run with the parameter blocks of the GPU render (GodRays/GodRaysGPU.h), against
// its CPU stages (GodRays/GodRaysPasses.h), on the fake host of SupportExt's tests, without a GPU or a render.
//
// Each case renders both ways: the image 0, the passes in the bands of the launches, with a budget so small that they
// split the regions and the rows, and the output. It then compares every sample: the same NaN or infinity, else a
// difference of at most 1e-5 of the CPU's value or 1e-6 (of the largest value that the filters read, for the wide
// range plate, whose negative lobes cancel large values), and for the integer depths 1 code value. The cases cross
// - the filters, Black Outside, Deringing, Max and Clamp;
// - transforms: both sampling directions, magnified and scaled down to the widest kernel, far away, and singular;
// - a center at a pixel's centre, where taps fall on the zeros of the filters, with rotations that keep them there;
// - plates of noise in [0, 1], of a wide range with negative values, and with NaN, infinite and huge samples;
// - windows across and beyond the source, a source smaller than the window, and none;
// - the components and depths, a mask, its Invert and Fringe, Mix, and the channels that aren't processed;
// - a transform attached to the source by the host, affine or a perspective;
// - color ratios beyond the float range.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "MockHost.h"
#include "SxCheck.h"

#include "ofxNatron.h" // kNatronOfxImageComponentXY
#include "ofxsFilter.h"
#include "ofxsMacros.h" // OFXS_PI
#include "GodRays/GodRaysPasses.h"
#include "GodRays/GodRaysGPU.h"

#include "ofxsGPUReference.h"
OFXS_GPU_REFERENCE_BEGIN
#include "GodRays/GodRaysKernels.h"
OFXS_GPU_REFERENCE_END

namespace {

using namespace OFX;
using namespace OFX::GodRaysPasses;
namespace R = OFX::GPUReference;

class BareEffect
    : public ImageEffect
{
public:
    using ImageEffect::ImageEffect;

private:
    void render(const RenderArguments& /*args*/) override {}
};

std::unique_ptr<BareEffect> gEffect;

std::uint32_t
hash(int x,
     int y,
     int c)
{
    std::uint32_t h = (std::uint32_t)x * 0x9E3779B1u ^ (std::uint32_t)y * 0x85EBCA77u ^ (std::uint32_t)c * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;

    return h ^ (h >> 15);
}

enum class PlateKind { eNoise, eWide, eSpecial, eNonFinite };

template <class PIX>
PIX
plateValue(PlateKind kind,
           int x,
           int y,
           int c)
{
    const std::uint32_t h = hash(x, y, c);
    const double u = (h & 0xffffu) / 65535.;
    if constexpr (!std::is_same<PIX, float>::value) {
        return (PIX)std::lround(u * (PIX)-1);
    } else {
        if (kind == PlateKind::eWide) {
            return (float)( ( (h >> 16) & 3u ) ? std::exp(12. * u - 6.) : -4. * u );
        }
        static const float special[] = { NAN, HUGE_VALF, -HUGE_VALF, 3e38f, -3e38f, 1e20f };
        if ( (kind == PlateKind::eSpecial) && ( ( (h >> 16) & 127u ) == 0 ) ) {
            return special[(h >> 23) % std::size(special)];
        }
        if ( (kind == PlateKind::eNonFinite) && ( ( (h >> 16) & 127u ) == 0 ) ) {
            return special[(h >> 23) % 3]; // (NaN and the infinities only)
        }

        return (float)u;
    }
}

// an image of n components over bounds, for the CPU (img) and for the kernels (desc, data)
template <class PIX>
struct TestImage
{
    std::vector<PIX> data;
    SxMock::Props props;
    std::unique_ptr<Image> img;
    OfxsGPUImageDesc desc = {};

    TestImage(const OfxRectI& bounds,
              int n,
              const char* id)
        : data( (std::size_t)(bounds.x2 - bounds.x1) * (std::size_t)(bounds.y2 - bounds.y1) * n )
    {
        const char* depth = (sizeof(PIX) == 1) ? kOfxBitDepthByte : (sizeof(PIX) == 2) ? kOfxBitDepthShort : kOfxBitDepthFloat;
        const char* comps = (n == 1) ? kOfxImageComponentAlpha : (n == 3) ? kOfxImageComponentRGB : kOfxImageComponentRGBA;
        SxMock::setImageProps(props, data.data(), bounds, bounds, comps, depth, kOfxImagePreMultiplied, id);
        if (n == 2) { // (which setImageProps doesn't have)
            props.s[kOfxImageEffectPropComponents] = { kNatronOfxImageComponentXY };
            props.i[kOfxImagePropRowBytes] = { (bounds.x2 - bounds.x1) * n * (int)sizeof(PIX) };
        }
        desc = OfxsGPUImageDesc{ bounds.x1, bounds.y1, bounds.x2, bounds.y2, (bounds.x2 - bounds.x1) * n, n, (int)(8 * sizeof(PIX)), 1 };
    }

    void open() { img = std::make_unique<Image>( props.handle() ); }

    void fill(PlateKind kind)
    {
        std::size_t i = 0;
        for (int y = desc.y1; y < desc.y2; ++y) {
            for (int x = desc.x1; x < desc.x2; ++x) {
                for (int c = 0; c < desc.nComponents; ++c) {
                    data[i++] = plateValue<PIX>(kind, x, y, c);
                }
            }
        }
    }

    const OFXS_GPU_UINT8* bytes() const { return reinterpret_cast<const OFXS_GPU_UINT8*>( data.data() ); }
    OFXS_GPU_UINT8* bytes() { return reinterpret_cast<OFXS_GPU_UINT8*>( data.data() ); }
};

struct Case
{
    std::string id;
    std::vector<Matrix3x3> inv; // the inverse transforms of the passes
    std::vector<char> invOk;
    FilterEnum filter = eFilterCubic;
    bool deringing = false;
    PlateKind plate = PlateKind::eNoise;
    OfxRectI source = { 0, 0, 40, 30 };
    bool hasSource = true;
    OfxRectI window = { -6, -5, 47, 34 };
    bool hasUpstream = false;
    Matrix3x3 upstream; // from the source to its image
    OfxsProcessChannels process = { true, true, true, true };
    GodRaysRenderParams p;
    double budget = 3e4; // taps per launch
};

// the inverse of the scale s and the rotation deg about the center (cx, cy), with a skew
Matrix3x3
inverseOf(double sx,
          double sy,
          double deg,
          double cx,
          double cy,
          double skew = 0.)
{
    const double a = deg * OFXS_PI / 180., c = std::cos(a), s = std::sin(a);
    const Matrix3x3 to(1., 0., cx, 0., 1., cy, 0., 0., 1.), from(1., 0., -cx, 0., 1., -cy, 0., 0., 1.);
    const Matrix3x3 inv(1. / sx, 0., 0., 0., 1. / sy, 0., 0., 0., 1.);
    const Matrix3x3 shear(1., -skew, 0., 0., 1., 0., 0., 0., 1.);
    const Matrix3x3 rot(c, s, 0., -s, c, 0., 0., 0., 1.);

    return to * inv * shear * rot * from;
}

// the passes of GodRays 2 for a transform of scale (sx, sy), rotation deg and skew: at the amounts 1/2, 1/4...
void
setPasses(Case* c,
          int steps,
          double sx,
          double sy,
          double deg,
          double skew = 0.,
          double cx = 17.3,
          double cy = 12.9)
{
    c->inv.clear();
    for (int i = 0; i < steps; ++i) {
        const double t = std::ldexp(1., -(i + 1));
        c->inv.push_back( inverseOf(std::pow(sx, t), std::pow(sy, t), deg * t, cx, cy, skew * t) );
    }
    c->invOk.assign(steps, 1);
    c->p.steps = steps;
}

int gSplit = 0; // the cases whose passes the budget splits
double gWorst = 0.; // the largest difference of the float cases, relative to their tolerance

// Renders the case both ways and compares
template <class PIX, int n, int maxValue>
void
run(const Case& cs)
{
    const GodRaysRenderParams& p = cs.p;
    TestImage<PIX> src(cs.source, n, "Source");
    src.fill(cs.plate);
    if (cs.hasUpstream) {
        SxMock::setImageTransform(src.props, cs.upstream.m);
    }
    src.open();
    TestImage<PIX> mask(OfxRectI{ 3, -2, 45, 27 }, 1, "Mask");
    mask.fill(PlateKind::eNoise);
    mask.open();
    TestImage<PIX> cpu(cs.window, n, "Output"), gpu(cs.window, n, "Output");
    cpu.open();
    const Image* s = cs.hasSource ? src.img.get() : nullptr;
    const Image* m = p.doMasking ? mask.img.get() : nullptr;

    double color0[n];
    std::vector<std::array<double, n> > ratio;
    godRaysPassColors<n>(p, color0, &ratio);
    GodRaysPlan plan;
    OfxRectI box0 = { 0, 0, 0, 0 };
    Matrix3x3 srcInv;
    bool srcTransformed = false;
    if (s) {
        plan.inv = cs.inv;
        plan.invOk = cs.invOk;
        box0 = godRaysSourceBox(*s, *cpu.img, &srcInv, &srcTransformed);
    }
    godRaysPlanRegions(cs.filter, p.blackOutside, box0, cs.window, &plan);
    const int passes = (int)plan.inv.size();

    const bool known = ofxsFilterDispatch<eFilterSetCubic>(cs.filter, cs.deringing, [&](auto f, auto d) {
        godRaysRenderPasses<PIX, n, maxValue, decltype(f)::value, decltype(d)::value>(*gEffect, p, plan, cs.window, srcTransformed, srcInv,
                                                                                      color0, ratio, s, m, cs.process, cpu.img.get());
    });
    if ( !SxCheck::count(known) ) {
        std::printf( "FAIL %s: filter\n", cs.id.c_str() );

        return;
    }

    // the kernels, as GodRaysPlugin::renderGPU()
    const OfxsGPUImageDesc absent = {};
    const bool hasImage = s && !Coords::rectIsEmpty(plan.regions[0]) && !Coords::rectIsEmpty(plan.regions[passes]);
    double largest = 0.; // of the images' finite values
    std::unique_ptr<TestImage<float> > img, next;
    int launches = 0;
    const auto launch = [&](auto* q, const OfxRectI& band, auto kernel) {
        q->win = godRaysGPUWindow(band);
        ++launches;
        R::forEachPixel(band, kernel);
    };
    if (hasImage) {
        const OfxRectI bounds = godRaysGPUImageBounds(plan);
        img = std::make_unique<TestImage<float> >(bounds, n, "Image");
        next = std::make_unique<TestImage<float> >(bounds, n, "Image");
        GodRaysGPUImage0Params p0 = godRaysGPUImage0Params(*s, src.desc, img->desc, plan.regions[0], srcTransformed, srcInv,
                                                           cs.filter, cs.deringing, p.blackOutside, color0);
        launch(&p0, plan.regions[0], [&](int ix, int iy) {
            R::godRaysGPUImage0( &p0, src.bytes(), img->bytes(), ix, iy );
        });
        for (int i = 0; i < passes; ++i) {
            for (float v : img->data) {
                largest = std::isfinite(v) ? (std::max)( largest, (double)std::abs(v) ) : largest;
            }
            std::fill(next->data.begin(), next->data.end(), NAN); // (a pixel out of the regions would show)
            GodRaysGPUPassParams q = godRaysGPUPassParams(plan, i, img->desc, next->desc, cs.filter, cs.deringing,
                                                          p.blackOutside, p.max, ratio[i].data());
            std::size_t area = 0;
            for (const OfxRectI& band : godRaysGPUPassBands(plan, i, q, cs.budget)) {
                area += (std::size_t)(band.x2 - band.x1) * (std::size_t)(band.y2 - band.y1);
                launch(&q, band, [&](int ix, int iy) { R::godRaysGPUPass( &q, img->bytes(), next->bytes(), ix, iy ); });
            }
            const OfxRectI& r = plan.regions[i + 1];
            SxCheck::check(area == (std::size_t)(r.x2 - r.x1) * (std::size_t)(r.y2 - r.y1), cs.id, "the bands cover the region");
            std::swap(img, next);
        }
    }
    GodRaysGPUOutputParams o = godRaysGPUOutputParams(p, hasImage, plan.boxes[passes], img ? img->desc : absent,
                                                      s ? src.desc : absent, m ? mask.desc : absent, gpu.desc, cs.process);
    launch(&o, cs.window, [&](int ix, int iy) {
        R::godRaysGPUOutput( &o, img ? img->bytes() : nullptr, s ? src.bytes() : nullptr, m ? mask.bytes() : nullptr,
                             gpu.bytes(), ix, iy );
    });

    std::size_t bad = 0;
    double worst = 0.;
    std::string where;
    for (std::size_t i = 0; i < cpu.data.size(); ++i) {
        const double a = (double)cpu.data[i], b = (double)gpu.data[i];
        bool ok;
        if ( !std::isfinite(a) || !std::isfinite(b) ) {
            ok = (std::isnan(a) && std::isnan(b)) || (a == b);
        } else {
            const double scale = (cs.plate == PlateKind::eNoise) ? std::abs(a) : (std::max)(std::abs(a), largest);
            const double tol = (maxValue == 1) ? (std::max)(1e-6, 1e-5 * scale) : 1.;
            const double e = std::abs(a - b) / tol;
            worst = (std::max)(worst, e);
            ok = (e <= 1.);
        }
        if (!ok && (bad++ == 0)) {
            const int w = cs.window.x2 - cs.window.x1, k = (int)i / n;
            where = "(" + std::to_string(cs.window.x1 + k % w) + ", " + std::to_string(cs.window.y1 + k / w) + ") " +
                    std::to_string(i % n) + ": CPU " + std::to_string(a) + ", kernels " + std::to_string(b);
        }
    }
    if (maxValue == 1) {
        gWorst = (std::max)(gWorst, worst);
    }
    if ( !SxCheck::count(bad == 0) ) {
        std::printf( "FAIL %s: %zu of %zu samples differ (at most %g of the tolerance), the first at %s\n", cs.id.c_str(), bad,
                     cpu.data.size(), worst, where.c_str() );
    }
    gSplit += (launches > passes + 2) ? 1 : 0;
}

const struct
{
    FilterEnum f;
    const char* name;
} kFilters[] = {
    { eFilterImpulse, "Impulse" }, { eFilterBox, "Box" }, { eFilterBilinear, "Bilinear" }, { eFilterCubic, "Cubic" },
    { eFilterKeys, "Keys" }, { eFilterSimon, "Simon" }, { eFilterRifman, "Rifman" }, { eFilterMitchell, "Mitchell" },
    { eFilterParzen, "Parzen" }, { eFilterNotch, "Notch" },
};

// the filters with their options, the transforms and the plates
void
testPasses()
{
    const struct
    {
        const char* name;
        double sx, sy, deg, skew;
    } transforms[] = {
        { "scale 0.5", 0.5, 0.5, 0., 0. },     { "scale 2.3", 2.3, 2.3, 0., 0. },   { "rotate 25", 0.9, 1.2, 25., 0. },
        { "rotate 170", 0.8, 0.8, 170., 0. },  { "skew", 1.1, 0.6, -40., 0.7 },     { "scale 1e-5", 1e-5, 1e-5, 10., 0. },
        { "scale 1, 0.001", 1., 1e-3, 0., 0. }, { "identity", 1., 1., 0., 0. },
    };
    for (const auto& f : kFilters) {
        for (const auto& t : transforms) {
            for (int o = 0; o < 6; ++o) {
                Case c;
                const bool wide = (t.sx < 0.01) || (t.sy < 0.01); // 258 taps per axis: fewer pixels
                setPasses(&c, wide ? 1 : 4, t.sx, t.sy, t.deg, t.skew);
                c.filter = f.f;
                c.p.blackOutside = (o % 2) == 0;
                c.deringing = (o == 1) || (o == 2);
                c.p.max = (o == 2) || (o == 5);
                c.p.clipNegative = (o == 3);
                c.plate = (o < 2) ? PlateKind::eNoise : (o < 4) ? PlateKind::eWide : PlateKind::eSpecial;
                c.p.toColor[0] = 0.2;
                c.p.toColor[1] = 0.7;
                c.p.toColor[2] = 2.5;
                c.p.gamma[1] = 2.2;
                if (wide) {
                    c.budget = 3e5; // (a pixel reads up to 1.4e5 taps)
                    c.window = OfxRectI{ 14, 10, 20, 15 };
                }
                c.id = std::string(f.name) + ", " + t.name + ", options " + std::to_string(o);
                run<float, 4, 1>(c);
            }
        }
    }
}

// Taps on the zeros of the filters' kernels: on the row and the column of a center at a pixel's centre, and everywhere
// for a rotation by a multiple of 90 degrees. The rounding of their weights must not decide whether their pixels widen
// the range of Deringing, or count as infinities and NaNs (kGodRaysMinWeight)
void
testZeroWeights()
{
    for (const auto& f : kFilters) {
        for (double scale : { 1., 0.7, 0.5 }) {
            for (double deg : { 0., 90., 180., 360. }) {
                for (int o = 0; o < 8; ++o) {
                    Case c;
                    setPasses(&c, 5, scale, scale, deg, 0., 12.5, 10.5);
                    c.filter = f.f;
                    c.p.blackOutside = (o & 1) == 0;
                    c.deringing = (o & 2) == 0;
                    c.plate = (o & 4) ? PlateKind::eSpecial : PlateKind::eNoise;
                    c.source = c.window = OfxRectI{ 0, 0, 24, 20 };
                    c.id = std::string(f.name) + ", centered on a pixel, scale " + std::to_string(scale) + ", rotate " +
                           std::to_string( (int)deg ) + ", options " + std::to_string(o);
                    run<float, 4, 1>(c);
                }
            }
        }
    }
}

// the windows, the sources, the components, the depths, the mask and the channels
void
testImages()
{
    const struct
    {
        const char* name;
        OfxRectI source, window;
        bool hasSource;
    } images[] = {
        { "window in the source", { 0, 0, 40, 30 }, { 11, 9, 29, 21 }, true },
        { "window beyond the source", { 0, 0, 40, 30 }, { 60, 40, 80, 50 }, true },
        { "small source", { 15, 11, 18, 13 }, { -5, -5, 40, 30 }, true },
        { "one-pixel source", { 16, 12, 17, 13 }, { 0, 0, 30, 25 }, true },
        { "no source", { 0, 0, 40, 30 }, { 0, 0, 20, 15 }, false },
    };
    for (const auto& im : images) {
        for (int o = 0; o < 8; ++o) {
            Case c;
            setPasses(&c, (o == 7) ? 0 : 5, 0.6, 0.7, 30.);
            c.source = im.source;
            c.window = im.window;
            c.hasSource = im.hasSource;
            c.budget = 1e9;
            c.p.blackOutside = (o % 2) == 0;
            c.p.doMasking = (o & 2) != 0;
            c.p.maskInvert = (o == 3);
            c.p.maskFringe = (o == 6);
            c.p.maskClamp = (o < 4) ? MaskClampEnum::eMaskClampWeight : MaskClampEnum::eMaskClampNone;
            c.p.mix = (o & 4) ? 0.3 : 1.;
            c.p.fromColor[1] = 0.8;
            c.p.toColor[0] = c.p.toColor[3] = 0.1;
            c.process.r = (o != 5);
            c.process.g = c.process.b = true;
            c.process.a = (o != 1) && (o != 5);
            c.filter = (o == 4) ? eFilterBox : eFilterCubic;
            const std::string id = std::string(im.name) + ", options " + std::to_string(o);
            c.id = id + ", RGBA float";
            run<float, 4, 1>(c);
            c.id = id + ", RGB float";
            run<float, 3, 1>(c);
            c.id = id + ", XY float";
            run<float, 2, 1>(c);
            c.id = id + ", Alpha float";
            run<float, 1, 1>(c);
            c.id = id + ", RGBA byte";
            run<unsigned char, 4, 255>(c);
            c.id = id + ", RGBA short";
            run<unsigned short, 4, 65535>(c);
            c.id = id + ", Alpha byte";
            run<unsigned char, 1, 255>(c);
        }
    }
}

// a transform that the host attached to the source: filtered in the image 0
void
testUpstream()
{
    // (no transform maps a pixel's centre to one of the source's, up to rounding: testUpstreamTies)
    const struct
    {
        const char* name;
        Matrix3x3 m;
    } ups[] = {
        { "magnified", Matrix3x3(1.7, 0.4, -5., -0.3, 1.5, 3., 0., 0., 1.) },
        { "scaled down", Matrix3x3(0.3, 0.05, 8.013, -0.04, 0.4, 7.021, 0., 0., 1.) },
        { "perspective", Matrix3x3(1., 0.1, 0., 0., 1., 0., 0.004, 0.01, 1.) },
        { "horizon", Matrix3x3(1., 0., 0., 0., 1., 0., 0., -0.06, 1.) },
        { "singular", Matrix3x3(0., 0., 0., 0., 0., 0., 0., 0., 0.) },
    };
    for (const auto& u : ups) {
        for (const auto& f : kFilters) {
            for (int o = 0; o < 4; ++o) {
                Case c;
                setPasses(&c, o, 0.7, 0.7, 12.);
                c.hasUpstream = true;
                c.upstream = u.m;
                c.filter = f.f;
                c.budget = 1e9;
                c.p.blackOutside = (o % 2) == 0;
                c.deringing = (o == 1) || (o == 2);
                c.id = std::string("upstream ") + u.name + ", " + f.name + ", options " + std::to_string(o);
                run<float, 4, 1>(c);
                if (f.f == eFilterCubic) {
                    c.id += ", byte";
                    run<unsigned char, 4, 255>(c);
                }
            }
        }
    }
}

// The one place where the kernels may differ from the CPU by more than the tolerance: where the position is the centre of
// a source pixel along an axis, up to rounding. Each side may take it exactly there, or just before or after it, and the
// CPU's own result jumps there in two cases:
// - with Mitchell and Deringing, which clamps to the two pixels around the position: the pixel and its neighbour on one
//   side. The other filters give the pixel's own value there, which both ranges hold;
// - with a NaN or an infinity in a neighbour, whose weight is 0 or a residue of rounding, for every filter but Impulse.
//   The class of the result may change.
// So a sample that differs must be the CPU's at a position moved by a billionth of a pixel along one axis or both, and
// only the tied samples may differ
void
testUpstreamTies()
{
    const double r2 = std::sqrt(0.5);
    const struct
    {
        const char* name;
        Matrix3x3 m;
        double tied; // the part of the pixels whose position is rounded to about the centre of a pixel along an axis
    } ups[] = {
        { "scale 3", Matrix3x3(3., 0., 0., 0., 3., 0., 0., 0., 1.), 5. / 9. },
        { "scale 5", Matrix3x3(5., 0., 0., 0., 5., 0., 0., 0., 1.), 9. / 25. },
        { "scale 3, rotate 90", Matrix3x3(0., -3., 90., 3., 0., 0., 0., 0., 1.), 5. / 9. },
        // (tied everywhere, but at positions that both sides compute exactly)
        { "scale 1/3", Matrix3x3(1. / 3., 0., 0., 0., 1. / 3., 0., 0., 0., 1.), 0. },
        { "translate 5, -3", Matrix3x3(1., 0., 5., 0., 1., -3., 0., 0., 1.), 0. },
        { "rotate 45", Matrix3x3(r2, -r2, 10., r2, r2, -5., 0., 0., 1.), 0. },
    };
    constexpr int n = 4;
    constexpr double kMove = 1e-9; // pixels
    const OfxRectI window = { 0, 0, 120, 90 };
    const double color0[n] = { 1., 1., 1., 1. };
    const auto classOf = [](float v) { return std::isnan(v) ? 3 : !std::isinf(v) ? 0 : (v > 0.f) ? 1 : 2; };
    for (PlateKind plate : { PlateKind::eNoise, PlateKind::eNonFinite }) {
        const bool finite = (plate == PlateKind::eNoise);
        std::size_t ties = 0, classes = 0;
        double largest = 0.;
        for (const auto& u : ups) {
            for (const auto& f : kFilters) {
                for (bool deringing : { false, true }) {
                    const std::string id = std::string("upstream ") + u.name + ", " + f.name + (deringing ? ", Deringing" : "") +
                                           (finite ? "" : ", NaN and infinities");
                    TestImage<float> src(OfxRectI{ 0, 0, 40, 30 }, n, "Source");
                    src.fill(plate);
                    SxMock::setImageTransform(src.props, u.m.m);
                    src.open();
                    TestImage<float> dst(window, n, "Output"), gpu(window, n, "Image");
                    dst.open();
                    Matrix3x3 inv;
                    bool transformed = false;
                    godRaysSourceBox(*src.img, *dst.img, &inv, &transformed);
                    GodRaysGPUImage0Params q = godRaysGPUImage0Params(*src.img, src.desc, gpu.desc, window, transformed, inv, f.f,
                                                                      deringing, true, color0);
                    q.win = godRaysGPUWindow(window);
                    R::forEachPixel(window, [&](int ix, int iy) { R::godRaysGPUImage0( &q, src.bytes(), gpu.bytes(), ix, iy ); });
                    std::vector<GodRaysBuffer<n> > cpu; // at the position, then moved
                    for (double my : { 0., -kMove, kMove }) {
                        for (double mx : { 0., -kMove, kMove }) {
                            cpu.emplace_back();
                            cpu.back().allocate(window);
                            const Matrix3x3 H = Matrix3x3(1., 0., mx, 0., 1., my, 0., 0., 1.) * inv;
                            const bool known = ofxsFilterDispatch<eFilterSetCubic>(f.f, deringing, [&](auto ff, auto d) {
                                godRaysFillImage0<float, n, decltype(ff)::value, decltype(d)::value>(*gEffect, *src.img, transformed,
                                                                                                    H, true, color0, &cpu.back());
                            });
                            SxCheck::check(known, id, "filter");
                        }
                    }
                    std::size_t bad = 0, unexplained = 0;
                    for (std::size_t i = 0; i < gpu.data.size(); ++i) {
                        const float g = gpu.data[i];
                        const auto same = [&](const GodRaysBuffer<n>& b) {
                            const float a = b.px[i];
                            if ( classOf(a) || classOf(g) ) {
                                return classOf(a) == classOf(g);
                            }

                            return std::abs( (double)a - g ) <= (std::max)( 1e-6, 1e-5 * std::abs(a) );
                        };
                        if ( same(cpu[0]) ) {
                            continue;
                        }
                        ++bad;
                        unexplained += std::none_of(cpu.begin() + 1, cpu.end(), same) ? 1 : 0;
                        if ( classOf(cpu[0].px[i]) != classOf(g) ) {
                            ++classes;
                        } else {
                            largest = (std::max)( largest, (double)std::abs(cpu[0].px[i] - g) );
                        }
                    }
                    SxCheck::check(unexplained == 0, id, "a sample that differs is the CPU's on the other side of a tie");
                    const bool canTie = finite ? ( deringing && (f.f == eFilterMitchell) ) : (f.f != eFilterImpulse);
                    SxCheck::check(bad <= (canTie ? u.tied * gpu.data.size() : 0.), id, "only the tied samples differ");
                    ties += bad;
                }
            }
        }
        if (finite) {
            // (a neighbour's weight is 1/18 there: along each axis, the choice moves the result by at most that part of the
            // range)
            SxCheck::check(largest <= 1. / 9., "the ties change a sample by at most 1/9, for a source in [0, 1]");
        }
        std::printf("ties after an attached transform, %s: %zu samples differ, %zu in class, the others by at most %.3g\n",
                    finite ? "finite source" : "NaN and infinities", ties, classes, largest);
    }
}

// The cost cap, on both sides of it, and the bands at the plug-in's budget
void
testCostCap()
{
    const struct
    {
        FilterEnum f;
        double w, wy; // the widths of the first pass
        double deg;
        bool gpu;
    } cases[] = {
        { eFilterMitchell, 44.7, 44.7, 0., true },   { eFilterMitchell, 44.8, 44.8, 0., false },
        { eFilterKeys, 64., 64., 0., false },        { eFilterKeys, 64., 1., 0., true },
        { eFilterMitchell, 1e3, 1e3, 0., false },    { eFilterMitchell, 64., 64., 20., false },
        { eFilterCubic, 64., 64., 0., true },        { eFilterCubic, 1e3, 1e3, 20., true },
        { eFilterBox, 1e3, 1e3, 0., true },          { eFilterImpulse, 1e3, 1e3, 20., true },
    };
    const OfxRectI window = { 0, 0, 1920, 1080 };
    for (const auto& k : cases) {
        Case c;
        setPasses(&c, 3, 1. / (k.w * k.w), 1. / (k.wy * k.wy), k.deg);
        GodRaysPlan plan;
        plan.inv = c.inv;
        plan.invOk = c.invOk;
        godRaysPlanRegions(k.f, false, window, window, &plan);
        const std::string id = "filter " + std::to_string( (int)k.f ) + ", width " + std::to_string(k.w) + ", rotate " + std::to_string(k.deg);
        SxCheck::check(godRaysGPUCanRender(plan, k.f) == k.gpu, id, "the cost cap");
        if (!k.gpu) {
            continue;
        }
        const double ratio[4] = { 1., 1., 1., 1. };
        const OfxsGPUImageDesc desc = { 0, 0, 1920, 1080, 1920 * 4, 4, 32, 1 };
        const GodRaysGPUPassParams q = godRaysGPUPassParams(plan, 0, desc, desc, k.f, false, false, false, ratio);
        const double taps = godRaysGPUPixelTaps(godRaysGPUPassAxes(plan.inv[0], k.f), k.f);
        const std::vector<OfxRectI> bands = godRaysGPUPassBands(plan, 0, q, kGodRaysGPULaunchTaps);
        double most = 0.;
        std::size_t few = 0;
        for (const OfxRectI& b : bands) {
            const double pixels = (double)(b.x2 - b.x1) * (b.y2 - b.y1);
            most = (std::max)(most, pixels * taps);
            few += (pixels < 2048.) ? 1 : 0;
        }
        SxCheck::check(most <= kGodRaysGPULaunchTaps, id, "no launch reads more taps than the budget");
        SxCheck::check(few <= 1, id, "every launch but the last has thousands of pixels");
    }
}

// passes that sample nothing or far away, and colors whose ratios the float range doesn't hold
void
testLimits()
{
    for (int o = 0; o < 4; ++o) {
        Case c;
        setPasses(&c, 3, 0.8, 0.8, 5.);
        c.budget = 1e9;
        c.p.blackOutside = (o % 2) == 0;
        c.p.max = (o >= 2);
        const std::string opt = ", options " + std::to_string(o);
        c.invOk[1] = 0;
        c.id = "a pass without an inverse" + opt;
        run<float, 4, 1>(c);
        c.invOk[1] = 1;
        c.inv[1] = Matrix3x3(1., 0., 1e6 + 0.37, 0., 1., -3e5 - 0.21, 0., 0., 1.);
        c.id = "a pass from far away" + opt;
        run<float, 4, 1>(c);
        c.inv[1] = Matrix3x3(1., 0., 1e12, 0., 1., 0., 0., 0., 1.);
        c.id = "a pass from beyond the int range" + opt;
        run<float, 4, 1>(c);
        c.inv[1] = Matrix3x3(0., 0., 12.3, 0., 0., 9.1, 0., 0., 1.);
        c.id = "a pass from one point" + opt;
        run<float, 4, 1>(c);
        setPasses(&c, 3, 0.8, 0.8, 5.);
        c.p.fromColor[0] = 1e-30;
        c.p.toColor[0] = 1e30;
        c.p.fromColor[1] = 1e35;
        c.p.toColor[1] = 1e-30;
        c.p.fromColor[2] = 1e-300;
        c.p.toColor[2] = 1e300;
        c.p.fromColor[3] = 0.;
        c.p.gamma[2] = 0.;
        c.id = "colors beyond the float range" + opt;
        c.plate = PlateKind::eSpecial; // (its tolerance: of the largest value)
        run<float, 4, 1>(c);
    }
}
} // namespace

int
main()
{
    SxMock::install();
    SxMock::Host host;
    SxMock::currentHost() = &host;
    // abort(), which the fake host doesn't have
    static OfxImageEffectSuiteV1 suite = *OFX::Private::gEffectSuite;
    suite.abort = [](OfxImageEffectHandle) { return 0; };
    OFX::Private::gEffectSuite = &suite;
    SxMock::Effect mock(&host);
    gEffect = std::make_unique<BareEffect>( mock.handle() );
    testPasses();
    testZeroWeights();
    testImages();
    testUpstream();
    testUpstreamTies();
    testCostCap();
    testLimits();
    gEffect.reset();
    SxCheck::check(gSplit > 100, "the budget splits the passes of more than 100 cases");
    std::printf("the largest float difference: %.3g of its tolerance\n", gWorst);

    return SxCheck::summary("functional_godrays_gpu_kernels");
}
