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

// functional_godrays_box_tiles: GodRays' Box under a perspective that the host concatenates from upstream (a CornerPin
// or Card3D before GodRays, kFnOfxPropMatrix2D on the source image), on the fake host of SupportExt's tests
// (SupportExt/tests/cmake/common/MockHost.h), without a render: hostDemo attaches only identity transforms.
//
// What it checks, through godRaysSampleFootprint (GodRaysSample.h), which both versions call for every filter but
// version 1's Impulse:
// - under an upstream keystone (and a rotated one), each tile rendered from the source that the host fetches for its
//   RoI equals the whole render, up to rounding, for the inverse transforms that GodRays composes with the upstream
//   one: the identity (version 2's image 0), a scale by 1/2 (a pass, a step of version 1) and a rotation with a
//   scale, with Black Outside on and off. The host maps the corners of the RoI through the upstream inverse and rounds
//   outward; the RoI modelled here is the box of the tile's whole pixels through GodRays' own transform, the least
//   that its RoI action asks for. The check bites: some footprints linearized at the pixel centre leave their tile's
//   fetched source; before the fix (https://github.com/NatronGitHub/openfx-misc/issues/643) those tiles differed from
//   the whole render;
// - under an affine upstream transform, Box is the footprint linearized at the pixel centre
//   (ofxsFilterInterpolate2DSuper), bit for bit, as before.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "MockHost.h"
#include "SxCheck.h"

#include "ofxsMacros.h" // OFXS_PI
#include "GodRays/GodRaysSample.h"

namespace {

constexpr int kNComponents = 4;
// a tile and the whole render integrate the same box, but relative to the origin of their source image's bounds
// (ofxsFilterIntegrateBox subtracts it), which differs: the box's fractional corners round differently, and the means
// differ by about 1 ulp (at most 6e-8 here; SupportExt's testBoxFoldedPerspective has the same tolerance)
constexpr double kTileTolerance = 1e-6;

// the source: a pattern with an edge at every pixel in x and y, so that a footprint that reads another region differs
float
pattern(int x,
        int y,
        int ch)
{
    const int v = ( (x * 7 + y * 13 + ch * 5) % 17 + 17 ) % 17;

    return (float)v / 16.f;
}

// an RGBA float image of the pattern over bounds, the source's RoD being rod
struct SourceImage
{
    std::vector<float> data;
    SxMock::Props props;

    SourceImage(const OfxRectI& bounds,
                const OfxRectI& rod)
        : data( (size_t)(bounds.x2 - bounds.x1) * (size_t)(bounds.y2 - bounds.y1) * kNComponents )
    {
        size_t i = 0;
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            for (int x = bounds.x1; x < bounds.x2; ++x) {
                for (int ch = 0; ch < kNComponents; ++ch) {
                    data[i++] = pattern(x, y, ch);
                }
            }
        }
        SxMock::setImageProps(props, data.data(), bounds, rod, kOfxImageComponentRGBA, kOfxBitDepthFloat, kOfxImageOpaque,
                              "Source");
    }
};

// the image of (x, y) by m; false behind the camera or at infinity
bool
project(const OFX::Matrix3x3& m,
        double x,
        double y,
        double* px,
        double* py)
{
    const OFX::Point3D p = m * OFX::Point3D(x, y, 1.);
    if ( !(p.z > 0.) ) {
        return false;
    }
    *px = p.x / p.z;
    *py = p.y / p.z;

    return true;
}

// the bounding box of the image of r by m; false (*out untouched) if a corner is behind the camera
bool
projectRect(const OFX::Matrix3x3& m,
            const OfxRectD& r,
            OfxRectD* out)
{
    OfxRectD b = { 0., 0., 0., 0. };
    for (int k = 0; k < 4; ++k) {
        double px, py;
        if ( !project(m, (k & 1) ? r.x2 : r.x1, (k & 2) ? r.y2 : r.y1, &px, &py) ) {
            return false;
        }
        b = (k == 0) ? OfxRectD{ px, py, px, py } :
            OfxRectD{ (std::min)(b.x1, px), (std::min)(b.y1, py), (std::max)(b.x2, px), (std::max)(b.y2, py) };
    }
    *out = b;

    return true;
}

OfxRectD
toRectD(const OfxRectI& r)
{
    return { (double)r.x1, (double)r.y1, (double)r.x2, (double)r.y2 };
}

// GodRays' sample of srcImg at the output pixel (x, y) through C (output pixels to the upstream source's pixels), as
// both versions compute it: black where the pixel's centre maps behind the camera
void
sample(const OFX::Matrix3x3& C,
       int x,
       int y,
       const OFX::Image* srcImg,
       bool blackOutside,
       float pix[kNComponents])
{
    const OFX::Point3D t = C * OFX::Point3D( (double)x + 0.5, (double)y + 0.5, 1. );
    if ( !(t.z > 0.) ) {
        std::fill(pix, pix + kNComponents, 0.f);

        return;
    }
    godRaysSampleFootprint<float, kNComponents, OFX::eFilterBox, false>(C, x, y, t.x, t.y, t.z, srcImg, blackOutside, pix);
}

// GodRays' own inverse transforms (output to its source, pixels)
struct Receiver
{
    const char* id;
    OFX::Matrix3x3 H;
};

std::vector<Receiver>
receivers()
{
    const double a = 10. * OFXS_PI / 180., ca = std::cos(a), sa = std::sin(a);

    return {
        { "identity (the image 0)", OFX::Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0., 1.) },
        { "scaled by 1/2 about (60, 800)", OFX::Matrix3x3(2., 0., -60., 0., 2., -800., 0., 0., 1.) },
        { "rotated by 10 degrees, scaled by 1/1.2", OFX::Matrix3x3(1.2 * ca, -1.2 * sa, 30., 1.2 * sa, 1.2 * ca, -40., 0., 0., 1.) },
    };
}

// an upstream node: its forward matrix in pixels (upstream source to GodRays' source), and its source
struct Upstream
{
    const char* id;
    OFX::Matrix3x3 M;
    OfxRectI srcB;
};

// The upstream source that the host fetches for the tile t of a receiver H: the box of the tile's whole pixels through
// H (the RoI, in GodRays' source), mapped through the upstream inverse Minv and rounded outward, within the source;
// the whole source where a corner is behind the upstream camera. False if that is empty.
bool
fetchedSource(const Upstream& u,
              const OFX::Matrix3x3& Minv,
              const OFX::Matrix3x3& H,
              const OfxRectI& t,
              OfxRectI* crop)
{
    OfxRectD roi = { 0., 0., 0., 0. };
    OfxRectD m = { -1e9, -1e9, 1e9, 1e9 };
    if ( projectRect(H, toRectD(t), &roi) ) {
        projectRect(Minv, roi, &m); // (m stays the whole plane if a corner is behind the camera)
    }
    *crop = {
        (std::max)( u.srcB.x1, (int)std::floor( (std::max)(m.x1, -1e9) ) ),
        (std::max)( u.srcB.y1, (int)std::floor( (std::max)(m.y1, -1e9) ) ),
        (std::min)( u.srcB.x2, (int)std::ceil( (std::min)(m.x2, 1e9) ) ),
        (std::min)( u.srcB.y2, (int)std::ceil( (std::min)(m.y2, 1e9) ) ),
    };

    return (crop->x1 < crop->x2) && (crop->y1 < crop->y2);
}

// Whether the footprint linearized at the centre of the output pixel (x, y) through C, whose centre maps inside the
// source srcB, leaves the fetched source crop where that is not the source's edge: where the filtering before the fix
// read pixels that the host didn't fetch
bool
footprintLeaves(const OFX::Matrix3x3& C,
                int x,
                int y,
                const OfxRectI& srcB,
                const OfxRectI& crop)
{
    const OFX::Point3D c = C * OFX::Point3D(x + 0.5, y + 0.5, 1.);
    if ( !(c.z > 0.) ) {
        return false;
    }
    const double fx = c.x / c.z, fy = c.y / c.z;
    if ( !( (srcB.x1 <= fx) && (fx <= srcB.x2) && (srcB.y1 <= fy) && (fy <= srcB.y2) ) ) {
        return false;
    }
    double J[4];
    OFX::ofxsFilterHomographyJacobian(C, c, J);
    const double hx = 0.5 * ( std::abs(J[0]) + std::abs(J[1]) ), hy = 0.5 * ( std::abs(J[2]) + std::abs(J[3]) );

    return ( (fx - hx < crop.x1) && (crop.x1 > srcB.x1) ) || ( (fx + hx > crop.x2) && (crop.x2 < srcB.x2) ) ||
           ( (fy - hy < crop.y1) && (crop.y1 > srcB.y1) ) || ( (fy + hy > crop.y2) && (crop.y2 < srcB.y2) );
}

// The Box render of the window win through C from the source img, RGBA rows packed over win
std::vector<float>
render(const OFX::Matrix3x3& C,
       const OfxRectI& win,
       const OFX::Image* img,
       bool blackOutside)
{
    const int w = win.x2 - win.x1;
    std::vector<float> out( (size_t)w * (size_t)(win.y2 - win.y1) * kNComponents );
    for (int y = win.y1; y < win.y2; ++y) {
        for (int x = win.x1; x < win.x2; ++x) {
            sample(C, x, y, img, blackOutside, &out[( (size_t)(y - win.y1) * w + (x - win.x1) ) * kNComponents]);
        }
    }

    return out;
}

// The tiles of 13x11 and 5x5 pixels of the window win of the receiver r, each rendered from its fetched source: the
// number of tiles that differ from the whole render full by more than kTileTolerance, and their largest difference;
// *tiles counts the tiles that see the source, and *bite the pixels whose linearized footprint leaves their tile's
// fetched source
int
differingTiles(const Upstream& u,
               const OFX::Matrix3x3& Minv,
               const Receiver& r,
               const OfxRectI& win,
               bool blackOutside,
               const std::vector<float>& full,
               int* tiles,
               int* bite,
               double* worst)
{
    const OFX::Matrix3x3 C = Minv * r.H;
    const int ww = win.x2 - win.x1;
    int differ = 0;
    for (const OfxPointI ts : { OfxPointI{ 13, 11 }, OfxPointI{ 5, 5 } }) {
        for (int ty = win.y1; ty < win.y2; ty += ts.y) {
            for (int tx = win.x1; tx < win.x2; tx += ts.x) {
                const OfxRectI t = { tx, ty, (std::min)(tx + ts.x, win.x2), (std::min)(ty + ts.y, win.y2) };
                OfxRectI crop;
                if ( !fetchedSource(u, Minv, r.H, t, &crop) ) {
                    continue; // (the tile doesn't see the source)
                }
                ++*tiles;
                SourceImage part(crop, u.srcB);
                const OFX::Image partImg( part.props.handle() );
                const std::vector<float> got = render(C, t, &partImg, blackOutside);
                bool same = true;
                for (int y = t.y1; y < t.y2; ++y) {
                    for (int x = t.x1; x < t.x2; ++x) {
                        const float* g = &got[( (size_t)(y - t.y1) * (t.x2 - t.x1) + (x - t.x1) ) * kNComponents];
                        const float* f = &full[( (size_t)(y - win.y1) * ww + (x - win.x1) ) * kNComponents];
                        for (int ch = 0; ch < kNComponents; ++ch) {
                            const double e = std::abs( (double)g[ch] - (double)f[ch] );
                            *worst = (std::max)(*worst, e);
                            same = same && (e <= kTileTolerance);
                        }
                        *bite += footprintLeaves(C, x, y, u.srcB, crop) ? 1 : 0;
                    }
                }
                differ += same ? 0 : 1;
            }
        }
    }

    return differ;
}

void
testPerspectiveTiles()
{
    const double ra = 20. * OFXS_PI / 180., rc = std::cos(ra), rs = std::sin(ra);
    const OFX::Matrix3x3 rotation(rc, -rs, 50. - 50. * rc + 450. * rs, rs, rc, 450. - 50. * rs - 450. * rc, 0., 0., 1.);
    const OFX::Matrix3x3 keystone100(1., 0., 0., 0., 1., 0., 0., 0.01, 1.);
    const Upstream ups[] = {
        { "keystone, horizon at 100 rows", keystone100, { 0, 0, 100, 900 } },
        { "keystone, horizon at 1000 rows", OFX::Matrix3x3(1., 0., 0., 0., 1., 0., 0., 0.001, 1.), { 0, 0, 100, 9000 } },
        { "rotated keystone", keystone100 * rotation, { 0, 0, 100, 900 } },
    };
    for (const Upstream& u : ups) {
        OFX::Matrix3x3 Minv;
        u.M.inverse(&Minv);
        SourceImage whole(u.srcB, u.srcB);
        const OFX::Image wholeImg( whole.props.handle() );
        // the image of the upstream source in GodRays' source, and a band at its top left, where it is compressed
        OfxRectD rb;
        if ( !SxCheck::count( projectRect(u.M, toRectD(u.srcB), &rb) ) ) {
            std::printf("FAIL Box, upstream %s: the source goes behind the camera\n", u.id);
            continue;
        }
        const OfxRectD band = { rb.x1 - 2., rb.y2 - 30., rb.x1 + 40., rb.y2 + 3. };
        int bite = 0;
        for (const Receiver& r : receivers()) {
            OFX::Matrix3x3 Hfwd;
            r.H.inverse(&Hfwd);
            OfxRectD w;
            if ( !SxCheck::count( projectRect(Hfwd, band, &w) ) ) {
                std::printf("FAIL Box, upstream %s, GodRays %s: the band goes behind the camera\n", u.id, r.id);
                continue;
            }
            const OfxRectI win = { (int)std::floor(w.x1), (int)std::floor(w.y1), (int)std::ceil(w.x2), (int)std::ceil(w.y2) };
            for (int bo = 0; bo < 2; ++bo) {
                const std::vector<float> full = render(Minv * r.H, win, &wholeImg, bo != 0);
                int tiles = 0, bites = 0;
                double worst = 0.;
                const int differ = differingTiles(u, Minv, r, win, bo != 0, full, &tiles, &bites, &worst);
                bite += bo ? 0 : bites; // (the same footprints with Black Outside on: counted once)
                if ( !SxCheck::count( (differ == 0) && (tiles != 0) ) ) {
                    std::printf("FAIL Box, upstream %s, GodRays %s, Black Outside %d: window %d %d %d %d, of %d tiles, %d differ from "
                                "the whole render by more than %g (at most %g)\n", u.id, r.id, bo, win.x1, win.y1, win.x2, win.y2, tiles,
                                differ, kTileTolerance, worst);
                }
            }
        }
        SxCheck::check(bite != 0, std::string("Box, upstream ") + u.id,
                       "no linearized footprint leaves its tile's fetched source (the check doesn't bite)");
        std::printf("Box, upstream %s: %d linearized footprints would leave their tile's fetched source\n", u.id, bite);
    }
}

void
testAffineUnchanged()
{
    // an affine upstream node: the composed transform is affine, and Box filters the footprint linearized at the pixel
    // centre (ofxsFilterInterpolate2DSuper), bit for bit
    const double a = 0.4, ca = std::cos(a), sa = std::sin(a);
    const OFX::Matrix3x3 M(0.7 * ca, -0.7 * sa, 40., 0.7 * sa, 0.7 * ca, -15., 0., 0., 1.);
    OFX::Matrix3x3 Minv;
    M.inverse(&Minv);
    const OfxRectI srcB = { 0, 0, 100, 100 };
    SourceImage src(srcB, srcB);
    const OFX::Image srcImg( src.props.handle() );
    for (const Receiver& r : receivers()) {
        const OFX::Matrix3x3 C = Minv * r.H;
        for (int bo = 0; bo < 2; ++bo) {
            int differ = 0;
            for (int y = -10; y < 90; ++y) {
                for (int x = -10; x < 90; ++x) {
                    float got[kNComponents], ref[kNComponents];
                    sample(C, x, y, &srcImg, bo != 0, got);
                    const OFX::Point3D t = C * OFX::Point3D(x + 0.5, y + 0.5, 1.);
                    double J[4];
                    OFX::ofxsFilterHomographyJacobian(C, t, J);
                    OFX::ofxsFilterInterpolate2DSuper<float, kNComponents, OFX::eFilterBox, false>(t.x / t.z, t.y / t.z, J[0], J[1], J[2], J[3],
                                                                                                    &srcImg, bo != 0, ref);
                    bool same = true;
                    for (int ch = 0; ch < kNComponents; ++ch) {
                        same = same && SxCheck::sameBits(got[ch], ref[ch]);
                    }
                    differ += same ? 0 : 1;
                }
            }
            if ( !SxCheck::count(differ == 0) ) {
                std::printf("FAIL Box, affine upstream, GodRays %s, Black Outside %d: %d pixels differ from the linearized footprint\n",
                            r.id, bo, differ);
            }
        }
    }
}

} // namespace

int
main()
{
    SxMock::install();
    testPerspectiveTiles();
    testAffineUnchanged();

    return SxCheck::summary("functional_godrays_box_tiles");
}
