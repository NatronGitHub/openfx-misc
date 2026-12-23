/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-misc <https://github.com/NatronGitHub/openfx-misc>,
 * (C) 2026 The Natron Developers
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
 * The driver of MatchGrade's Match Different Clip (Pitié) checks (MatchGrade.md, section 14.3):
 * MatchGradeIDT.cpp and MatchGradeRegrain.cpp on the cases that MatchGrade/tests/idt_check.py
 * writes, whose results it compares with idt_reference.py. Files are raw little-endian arrays.
 *
 *   test_idt subset COUNT STATE OUT                 uint64 kept indices
 *   test_idt random COUNT SEED OUT                  float64 6 x 3 axes per iteration
 *   test_idt table OUT                              float64 50 x 9 axes
 *   test_idt analyze SRC TGT ITER RANDOM SEED RELAX BINS ACESCCT N LOG DIR
 *       SRC, TGT: float32 RGB; writes DIR/values.f32, DIR/tail.bin, DIR/domain.f64
 *   test_idt apply TAIL IN OUT                      float64 RGB through the decoded transport
 *   test_idt bake TAIL N LOG LO0 LO1 LO2 HI0 HI1 HI2 OUT   float32 node values
 *   test_idt regrain SRC GRADED W H SMOOTHNESS OUT  float32 RGB, rows from the top
 *   test_idt resize IN W H W2 H2 OUT                float64 RGB
 *   test_idt decode TAIL                            prints "accepted" or "refused"
 *   test_idt self                                   the checks that need no reference
 *
 * A clean-room implementation, written from a specification (see MatchGradeIDT.h).
 */

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

#include "MatchGradeIDT.h"
#include "MatchGradeIDTAxes.h"
#include "MatchGradeRegrain.h"
#include "MatchGradeUtil.h"

using namespace MatchGrade;

namespace {

template <class T>
std::vector<T>
readArray(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    const std::vector<char> bytes( (std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>() );
    if ( !f.good() && !f.eof() ) {
        std::fprintf(stderr, "test_idt: cannot read %s\n", path.c_str() );
        std::exit(2);
    }
    std::vector<T> v(bytes.size() / sizeof(T));
    if ( !v.empty() ) {
        std::memcpy(v.data(), bytes.data(), v.size() * sizeof(T));
    }

    return v;
}

template <class T>
void
writeArray(const std::string& path,
           const std::vector<T>& v)
{
    std::ofstream f(path, std::ios::binary);
    if ( !v.empty() ) {
        f.write( reinterpret_cast<const char*>( v.data() ), static_cast<std::streamsize>(v.size() * sizeof(T)) );
    }
    if ( !f.good() ) {
        std::fprintf(stderr, "test_idt: cannot write %s\n", path.c_str() );
        std::exit(2);
    }
}

bool
noCancel(double)
{
    return false;
}

int failures = 0;

void
check(bool ok,
      const char* what)
{
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    if (!ok) {
        ++failures;
    }
}

// A one-iteration tail with one axis set, for the decoder's checks.
std::vector<unsigned char>
smallTail(int K,
          int N,
          double d0,
          double d1)
{
    std::vector<unsigned char> b;
    putU32(&b, 0);
    putU32(&b, 1);
    putU32(&b, static_cast<std::uint32_t>(K));
    putU32(&b, static_cast<std::uint32_t>(N));
    putF64(&b, 1.);
    for (int p = 0; p < K; ++p) {
        for (int c = 0; c < 3; ++c) {
            putF64(&b, (p % 3) == c ? 1. : 0.);
        }
    }
    for (int p = 0; p < K; ++p) {
        putF64(&b, d0);
    }
    for (int p = 0; p < K; ++p) {
        putF64(&b, d1);
    }
    for (int p = 0; p < K; ++p) {
        for (int k = 0; k < N; ++k) {
            putF64(&b, k);
        }
    }

    return b;
}

// The checks that need no reference: the decoder's refusals, the round trips, and the errors.
int
selfChecks()
{
    IdtMap m;
    check(m.decode( smallTail(3, 4, 0., 1.) ), "a well-formed tail is accepted");
    {
        double x[3] = {0.25, 0.5, 0.75}, y[3];
        m.apply(x, y);
        check(y[0] == 0.25 && y[1] == 0.5 && y[2] == 0.75, "an identity map gives the identity (Linear)");
        const double bad[3] = {0.5, std::numeric_limits<double>::infinity(), 0.5};
        m.apply(bad, y);
        check(std::isnan(y[0]) && std::isnan(y[1]) && std::isnan(y[2]), "a non-finite channel gives NaN in all three");
    }
    check(m.encode() == smallTail(3, 4, 0., 1.), "decode then encode gives the same bytes");
    check(!m.decode( smallTail(0, 4, 0., 1.) ), "K_ax 0 is refused");
    check(!m.decode( smallTail(7, 4, 0., 1.) ), "K_ax 7 is refused");
    check(!m.decode( smallTail(3, 1, 0., 1.) ), "N_b 1 is refused");
    check(!m.decode( smallTail(2, 4, 0., 1.) ), "two axes (singular) are refused");
    check(m.decode( smallTail(3, 4, 1., 1.) ), "a range of zero width is accepted");
    {
        double x[3] = {0.25, 0.5, 0.75}, y[3];
        m.apply(x, y);
        check(y[0] == 0.25 && y[1] == 0.5 && y[2] == 0.75, "a range of zero width maps as the identity");
    }
    check(!m.decode( smallTail(3, 4, 1., 0.5) ), "a reversed range is refused");
    check(!m.decode( smallTail(3, 4, 0., std::numeric_limits<double>::infinity()) ), "a non-finite value is refused");
    {
        std::vector<unsigned char> t = smallTail(3, 4, 0., 1.);
        t.push_back(0);
        check(!m.decode(t), "a trailing byte is refused");
        t.resize(t.size() - 2);
        check(!m.decode(t), "a truncated tail is refused");
        t = smallTail(3, 4, 0., 1.);
        t[0] = 2;
        check(!m.decode(t), "working space 2 is refused");
    }
    {
        // the empty transport: 8 bytes
        IdtMap e;
        e.reset(true);
        check(e.encode().size() == 8, "the empty transport is 8 bytes");
        check(e.decode( e.encode() ) && e.iterations() == 0, "the empty transport decodes");
    }
    {
        // the analysis's invalid settings and the size of a default tail
        DifferentSamples s;
        for (int i = 0; i < 300; ++i) {
            const float c[3] = { i / 300.f, (i * 7 % 300) / 300.f, (i * 13 % 300) / 300.f };
            s.source.selected.insert(s.source.selected.end(), c, c + 3);
            s.target.selected.insert(s.target.selected.end(), c, c + 3);
        }
        s.source.domain = s.source.selected;
        s.target.domain = s.target.selected;
        Analysis a;
        IdtSettings st;
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eOK && a.transport.size() == 73368,
              "the default analysis's tail is 73368 bytes");
        check(a.threshold == 0 && a.weights.size() == 729 && a.weights[0] == 1.f, "every node is trusted");
        st.iterations = 51;
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eInvalid, "Optimised with 51 iterations is invalid");
        st.iterations = 10;
        st.bins = 1;
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eInvalid, "1 bin is invalid");
        st.bins = 300;
        st.relaxation = std::numeric_limits<double>::quiet_NaN();
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eInvalid, "a NaN relaxation is invalid");
        st.relaxation = std::numeric_limits<double>::infinity();
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eInvalid, "an infinite relaxation is invalid");
        st.relaxation = 1.;
        st.iterations = -1;
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eInvalid, "-1 iterations is invalid");
        DifferentSamples empty = s;
        empty.target.selected.clear();
        check(analyzeIdt(empty, 9, true, st, noCancel, &a) == IdtStatus::eOK && a.transport.size() == 8,
              "an empty selection gives the identity analysis, even with invalid settings");
        st.iterations = 10;
        check(analyzeIdt(s, 9, true, st, [](double) { return true; }, &a) == IdtStatus::eAborted, "a cancel aborts");
        st.random = true;
        st.iterations = 60;
        check(analyzeIdt(s, 9, true, st, noCancel, &a) == IdtStatus::eOK && a.transport.size() > 73368,
              "Random allows more than 50 iterations");
        // identical clouds: the map is the identity at the bin centres, up to rounding
        IdtSettings one;
        one.iterations = 1;
        one.acescct = false;
        std::vector<double> src(s.source.selected.begin(), s.source.selected.end());
        const std::vector<double> tgt = src;
        IdtMap fitted;
        check(idtFit(&src, tgt, one, noCancel, &fitted) == IdtStatus::eOK, "one iteration fits");
        double worst = 0.;
        for (std::size_t i = 0; i < src.size(); ++i) {
            worst = (std::max)(worst, std::fabs(src[i] - tgt[i]));
        }
        std::printf("identical clouds: largest move %g\n", worst);
        check(worst < 1e-12, "identical clouds do not move (no one-bin offset)");
    }
    {
        // Smoothness 0: the graded frame, bit for bit
        const int w = 30, h = 25;
        std::vector<float> src(3 * w * h), graded(3 * w * h), out;
        for (std::size_t i = 0; i < src.size(); ++i) {
            src[i] = static_cast<float>( (i * 37 % 101) / 80. );
            graded[i] = static_cast<float>( (i * 53 % 97) / 70. - 0.1 );
        }
        check(regrainGraded(src, graded, w, h, 0., [] { return false; }, &out) == IdtStatus::eOK &&
              std::memcmp( out.data(), graded.data(), graded.size() * sizeof(float) ) == 0,
              "Smoothness 0 gives the graded frame bit for bit");
        check(regrainGraded(src, graded, w, h, 1., [] { return true; }, &out) == IdtStatus::eAborted,
              "an abort stops the regraining");
    }

    return failures ? 1 : 0;
} // selfChecks

} // namespace

int
main(int argc,
     char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: test_idt COMMAND ... (see the source)\n");

        return 2;
    }
    const std::string cmd = argv[1];
    auto arg = [&](int i) -> std::string {
        if (i >= argc) {
            std::fprintf(stderr, "test_idt %s: missing argument %d\n", cmd.c_str(), i);
            std::exit(2);
        }

        return argv[i];
    };
    if (cmd == "self") {
        return selfChecks();
    }
    if (cmd == "subset") {
        const std::vector<std::size_t> idx = idtSubset( std::stoull( arg(2) ), std::stoull( arg(3) ) );
        writeArray( arg(4), std::vector<std::uint64_t>( idx.begin(), idx.end() ) );

        return 0;
    }
    if (cmd == "random") {
        writeArray( arg(4), idtRandomAxes( std::stoi( arg(2) ), std::stoull( arg(3) ) ) );

        return 0;
    }
    if (cmd == "table") {
        std::vector<double> t(&kIdtOptimisedAxes[0][0], &kIdtOptimisedAxes[0][0] + 9 * kIdtOptimisedBases);
        writeArray(arg(2), t);

        return 0;
    }
    if (cmd == "analyze") {
        DifferentSamples s;
        s.source.selected = readArray<float>( arg(2) );
        s.target.selected = readArray<float>( arg(3) );
        s.source.domain = s.source.selected;
        s.target.domain = s.target.selected;
        IdtSettings st;
        st.iterations = std::stoi( arg(4) );
        st.random = std::stoi( arg(5) ) != 0;
        st.seed = std::stoull( arg(6) );
        st.relaxation = std::stod( arg(7) );
        st.bins = std::stoi( arg(8) );
        st.acescct = std::stoi( arg(9) ) != 0;
        const int n = std::stoi( arg(10) );
        const bool log = std::stoi( arg(11) ) != 0;
        const std::string dir = arg(12);
        Analysis a;
        const IdtStatus status = analyzeIdt(s, n, log, st, noCancel, &a);
        if (status != IdtStatus::eOK) {
            std::printf("status %d\n", static_cast<int>(status) );

            return 1;
        }
        writeArray(dir + "/values.f32", a.values);
        writeArray(dir + "/tail.bin", a.transport);
        writeArray(dir + "/domain.f64", std::vector<double>{a.lo[0], a.lo[1], a.lo[2], a.hi[0], a.hi[1], a.hi[2]});

        return 0;
    }
    if ( (cmd == "apply") || (cmd == "bake") || (cmd == "decode") ) {
        IdtMap m;
        const bool ok = m.decode( readArray<unsigned char>( arg(2) ) );
        if (cmd == "decode") {
            std::printf("%s\n", ok ? "accepted" : "refused");

            return 0;
        }
        if (!ok) {
            std::fprintf(stderr, "test_idt %s: the tail is refused\n", cmd.c_str() );

            return 1;
        }
        if (cmd == "apply") {
            std::vector<double> x = readArray<double>( arg(3) );
            for (std::size_t i = 0; i + 2 < x.size(); i += 3) {
                const double in[3] = { x[i], x[i + 1], x[i + 2] };
                m.apply(in, &x[i]);
            }
            writeArray(arg(4), x);

            return 0;
        }
        const int n = std::stoi( arg(3) );
        const bool log = std::stoi( arg(4) ) != 0;
        const double lo[3] = { std::stod( arg(5) ), std::stod( arg(6) ), std::stod( arg(7) ) };
        const double hi[3] = { std::stod( arg(8) ), std::stod( arg(9) ), std::stod( arg(10) ) };
        std::vector<float> values;
        idtBake(m, n, log, lo, hi, noCancel, &values);
        writeArray(arg(11), values);

        return 0;
    }
    if (cmd == "regrain") {
        const std::vector<float> src = readArray<float>( arg(2) );
        const std::vector<float> graded = readArray<float>( arg(3) );
        const int w = std::stoi( arg(4) ), h = std::stoi( arg(5) );
        if ( ( src.size() != static_cast<std::size_t>(3) * w * h) || (graded.size() != src.size() ) ) {
            std::fprintf(stderr, "test_idt regrain: the frames are not %d x %d\n", w, h);

            return 2;
        }
        std::vector<float> out;
        regrainGraded(src, graded, w, h, std::stod( arg(6) ), [] { return false; }, &out);
        writeArray(arg(7), out);

        return 0;
    }
    if (cmd == "resize") {
        std::vector<double> out;
        regrainResize(readArray<double>( arg(2) ), std::stoi( arg(3) ), std::stoi( arg(4) ), std::stoi( arg(5) ),
                      std::stoi( arg(6) ), &out);
        writeArray(arg(7), out);

        return 0;
    }
    std::fprintf(stderr, "test_idt: unknown command %s\n", cmd.c_str() );

    return 2;
} // main
