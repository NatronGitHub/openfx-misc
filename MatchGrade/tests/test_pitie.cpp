/* SPDX-License-Identifier: GPL-2.0-or-later */
/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
 * Port of colour-transfer, https://github.com/frcs/colour-transfer, (c) F. Pitie 2007,
 * used under GPL-2.0-or-later with the author's permission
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

// Test driver for pitie.h: runs the IDT, the subset, the regraining and the LUT bake on
// the inputs that cpp_check.py prepare writes, and writes the results for
// cpp_check.py compare. Build and run under /tmp/ff9 only.
// Usage: test_pitie CASEDIR
#include "pitie.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static std::vector<double>
readBin(const std::string& p)
{
    std::vector<double> v;
    std::FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) {
        return v;
    }
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    v.resize(std::size_t(n) / sizeof(double));
    if (std::fread(v.data(), sizeof(double), v.size(), f) != v.size()) {
        v.clear();
    }
    std::fclose(f);

    return v;
}

static std::vector<float>
readFloats(const std::string& p)
{
    std::vector<float> v;
    std::FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) {
        return v;
    }
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    v.resize(std::size_t(n) / sizeof(float));
    if (std::fread(v.data(), sizeof(float), v.size(), f) != v.size()) {
        v.clear();
    }
    std::fclose(f);

    return v;
}

static void
writeBin(const std::string& p,
         const std::vector<double>& v)
{
    std::FILE* f = std::fopen(p.c_str(), "wb");
    std::fwrite(v.data(), sizeof(double), v.size(), f);
    std::fclose(f);
}

static double
seconds(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

int
main(int argc,
     char** argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "usage: test_pitie CASEDIR\n");

        return 2;
    }
    const std::string d = argv[1];
    {
        // subset case: subset.txt holds "count seed"; writes the kept indices
        std::ifstream sf(d + "/subset.txt");
        unsigned long long count, seed;
        if (sf >> count >> seed) {
            std::vector<std::size_t> idx;
            OFX::Pitie::subsetIndices(std::size_t(count), seed, &idx);
            std::vector<unsigned long long> out(idx.begin(), idx.end());
            std::FILE* f = std::fopen( (d + "/cpp_subset.bin").c_str(), "wb" );
            std::fwrite(out.data(), sizeof(unsigned long long), out.size(), f);
            std::fclose(f);

            return 0;
        }
    }
    {
        // regrain case: regrain.txt holds "width height smoothness"; i0.bin and
        // ir.bin are float32 (height, width, 3) sRGB values in [0, 1]
        std::ifstream rf(d + "/regrain.txt");
        int w, h;
        double smooth;
        if (rf >> w >> h >> smooth) {
            std::vector<float> i0 = readFloats(d + "/i0.bin"), ir = readFloats(d + "/ir.bin");
            if ( (i0.size() != std::size_t(w) * h * 3) || (ir.size() != i0.size()) ) {
                std::fprintf(stderr, "bad regrain inputs\n");

                return 2;
            }
            std::vector<double> out(i0.size());
            auto t0 = std::chrono::steady_clock::now();
            const OFX::Pitie::StatusEnum st = OFX::Pitie::regrain(i0.data(), ir.data(), w, h, smooth, out.data(),
                                                                  [] { return false; });
            const double dt = seconds(t0);
            int calls = 0;
            std::vector<float> outf(i0.size());
            const OFX::Pitie::StatusEnum sa = OFX::Pitie::regrain(i0.data(), ir.data(), w, h, smooth, outf.data(),
                                                                  [&calls] { return ++calls >= 3; });
            std::FILE* log = std::fopen( (d + "/cpp_times.txt").c_str(), "w" );
            std::fprintf(log, "regrain %.6f status %d\nabort_status %d calls %d\n", dt, int(st), int(sa), calls);
            std::fclose(log);
            writeBin(d + "/cpp_regrain.bin", out);

            return st == OFX::Pitie::eStatusOK ? 0 : 1;
        }
    }
    std::ifstream pf(d + "/params.txt");
    int iterations, rotations, bins, matlabOffset, lutN, isLog, space;
    unsigned long long seed;
    double relaxation;
    if ( !(pf >> iterations >> rotations >> seed >> relaxation >> bins >> matlabOffset >> lutN >> isLog >> space) ) {
        std::fprintf(stderr, "bad params.txt\n");

        return 2;
    }
    std::vector<double> src = readBin(d + "/src.bin"), tgt = readBin(d + "/tgt.bin");
    std::vector<double> srcW = readBin(d + "/srcw.bin"), tgtW = readBin(d + "/tgtw.bin");
    std::vector<double> dom = readBin(d + "/domain.bin"); // lo[3], hi[3] for the bake, in the pre-LUT's units
    auto never = [] { return false; };
    std::FILE* log = std::fopen( (d + "/cpp_times.txt").c_str(), "w" );
    OFX::Pitie::Params p;
    p.iterations = iterations;
    p.rotations = rotations ? OFX::Pitie::eRotationsRandom : OFX::Pitie::eRotationsOptimised;
    p.seed = seed;
    p.relaxation = relaxation;
    p.bins = bins;
    p.matlabOffset = matlabOffset != 0;
    std::vector<double> rot;
    OFX::Pitie::makeRotations(p, &rot);
    writeBin(d + "/cpp_rot.bin", rot);
    const OFX::Pitie::SpaceEnum sp = space ? OFX::Pitie::eSpaceACEScct : OFX::Pitie::eSpaceLinear;
    OFX::Pitie::Transport tr;
    auto t0 = std::chrono::steady_clock::now();
    for (double& v : src) {
        v = OFX::Pitie::encode(v, sp);
    }
    for (double& v : tgt) {
        v = OFX::Pitie::encode(v, sp);
    }
    const OFX::Pitie::StatusEnum st = OFX::Pitie::idt(src.data(), srcW.empty() ? nullptr : srcW.data(), src.size() / 3,
                                                      tgt.data(), tgtW.empty() ? nullptr : tgtW.data(), tgt.size() / 3,
                                                      p, &tr, never);
    std::fprintf(log, "idt %.6f\n", seconds(t0));
    if (st != OFX::Pitie::eStatusOK) {
        std::fprintf(stderr, "idt failed: %d\n", int(st));

        return 1;
    }
    for (double& v : src) {
        v = OFX::Pitie::decode(v, sp);
    }
    std::fprintf(log, "idt_with_encode %.6f\n", seconds(t0));
    writeBin(d + "/cpp_moved.bin", src);
    if (lutN > 0) {
        std::vector<double> lut(std::size_t(lutN) * lutN * lutN * 3);
        t0 = std::chrono::steady_clock::now();
        OFX::Pitie::bakeLut(tr, &dom[0], &dom[3], lutN, isLog != 0, sp, lut.data(), never);
        std::fprintf(log, "bake %.6f\n", seconds(t0));
        writeBin(d + "/cpp_lut.bin", lut);
    }
    // the abort hook: an abort at the first check must stop the IDT
    {
        std::vector<double> s2 = readBin(d + "/src.bin"); // (linear: only the abort is checked)
        int calls = 0;
        const OFX::Pitie::StatusEnum sa = OFX::Pitie::idt(s2.data(), nullptr, s2.size() / 3, tgt.data(), nullptr, tgt.size() / 3,
                                                          p, &tr, [&calls] { return ++calls >= 2; });
        std::fprintf(log, "abort_status %d calls %d\n", int(sa), calls);
    }
    std::fclose(log);

    return 0;
}
