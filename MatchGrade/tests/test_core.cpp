/* SPDX-License-Identifier: GPL-2.0-or-later */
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
 * MatchGrade's functional check of its core and its files (MatchGrade.md, sections 6.4 and 11),
 * a ctest program (functional_matchgrade_core):
 * - the bases E_k: each E_1 to E_60 is rebuilt from the angles and the row order of
 *   MatchGradeBases.h and compared with basis(k), E_1 is the identity, and every E_k up to 70
 *   (the generated ones included) has orthonormal rows;
 * - the .csp: the linear round trip is exact (values, weights, domain, threshold, CRLF line ends),
 *   the log one within float32 rounding; the METADATA block meets the constraints of section 11;
 *   a damaged CRC loads the plug-in's keys with unit weights and the threshold 0; a file without
 *   the block (another tool's) loads, its log pre-LUT resampled; a 1D file, a block without its
 *   end and a truncated body are refused;
 * - with MATCHGRADE_TEST_OCIO (CMake defines it when it finds OpenColorIO): OpenColorIO's readers
 *   read the linear .csp and .cube within 1e-6 of the plug-in's application inside the domain, and
 *   the CDL files within 1e-6 under a version-1 configuration (within 1e-5 where s x + o >= 0 under
 *   version 2, whose CDL_NO_CLAMP leaves negative values alone); the log .csp and .cube figures are
 *   printed, not checked (section 11 gives them).
 * - Auto Detect's samples (MatchGrade.md, section 7): on a linear first reference frame followed
 *   by two frames uniform in Cineon code, the default build pools the frames and chooses the log
 *   pre-LUT; a MATCHGRADE_NX_COMPAT build reads the first frame alone and chooses linear
 *   (MatchGrade-compat.md, section 2.5), in both reference tasks, also when an empty frame comes
 *   before it; the frames are recorded through the core's endReferenceFrame, which the plug-in
 *   calls.
 * Exits 1 if a check fails.
 */

#include "MatchGradeBases.h"
#include "MatchGradeCore.h"
#include "MatchGradeExport.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifdef MATCHGRADE_TEST_OCIO
#include <OpenColorIO/OpenColorIO.h>
namespace OCIO = OCIO_NAMESPACE;
#endif

using namespace MatchGrade;

namespace {
int failures = 0;

// CHECK(c, report): counts a failure and runs report (a std::printf call that says what failed)
// when c is false; the report's format is then a literal argument of std::printf itself, which
// .github/tools/check-percent-strings.py recognises
#define CHECK(c, report) \
    do { \
        if ( !(c) ) { \
            ++failures; \
            std::printf("FAIL line %d: ", __LINE__); \
            report; \
            std::printf("\n"); \
        } \
    } while (0)

// E_k from its stored angles (units of pi/4) and row order, as MatchGrade.md section 6.4 states it
void
basisFromTable(const Basis& b,
               double E[3][3])
{
    const double pi = 3.14159265358979323846;
    const double tz = pi / 4. * b.uz, tx = pi / 4. * b.ux, ty = pi / 4. * b.uy;
    const double Rz[3][3] = {{std::cos(tz), -std::sin(tz), 0.}, {std::sin(tz), std::cos(tz), 0.}, {0., 0., 1.}};
    const double Rx[3][3] = {{1., 0., 0.}, {0., std::cos(tx), -std::sin(tx)}, {0., std::sin(tx), std::cos(tx)}};
    const double Ry[3][3] = {{std::cos(ty), 0., std::sin(ty)}, {0., 1., 0.}, {-std::sin(ty), 0., std::cos(ty)}};
    double ZX[3][3] = {}, R[3][3] = {};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            for (int m = 0; m < 3; ++m) {
                ZX[r][c] += Rz[r][m] * Rx[m][c];
            }
        }
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            for (int m = 0; m < 3; ++m) {
                R[r][c] += ZX[r][m] * Ry[m][c];
            }
        }
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            E[b.perm[r]][c] = R[r][c];
        }
    }
}

void
checkBases()
{
    double worstTable = 0., worstOrtho = 0.;
    for (int k = 1; k <= 70; ++k) {
        double E[3][3];
        basis(k, E);
        if (k <= kBasisCount) {
            const Basis& b = kBases[k - 1];
            int seen[3] = {0, 0, 0};
            for (int r = 0; r < 3; ++r) {
                CHECK(b.perm[r] >= 0 && b.perm[r] < 3, std::printf("E_%d: row index %d", k, b.perm[r]));
                if (b.perm[r] >= 0 && b.perm[r] < 3) {
                    ++seen[b.perm[r]];
                }
                CHECK(b.uz >= 0. && b.uz < 1. && b.ux >= 0. && b.ux < 1. && b.uy >= 0. && b.uy < 1., std::printf("E_%d: an angle outside [0, pi/4)", k));
            }
            CHECK(seen[0] == 1 && seen[1] == 1 && seen[2] == 1, std::printf("E_%d: the rows are not a permutation", k));
            double T[3][3];
            basisFromTable(b, T);
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    worstTable = std::max(worstTable, std::fabs(T[r][c] - E[r][c]));
                }
            }
        }
        for (int r = 0; r < 3; ++r) {
            for (int s = 0; s < 3; ++s) {
                const double d = E[r][0] * E[s][0] + E[r][1] * E[s][1] + E[r][2] * E[s][2];
                worstOrtho = std::max(worstOrtho, std::fabs(d - (r == s ? 1. : 0.)));
            }
        }
        if (k == 1) {
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    CHECK(E[r][c] == (r == c ? 1. : 0.), std::printf("E_1 is not the identity"));
                }
            }
        }
    }
    CHECK(worstTable <= 1e-15, std::printf("the bases differ from their table by %g", worstTable));
    CHECK(worstOrtho <= 1e-12, std::printf("the bases are not orthonormal: %g", worstOrtho));
    std::printf("bases E_1 to E_70: table %.3g, orthonormality %.3g\n", worstTable, worstOrtho);
}

Analysis
makeAnalysis(int n,
             bool log,
             unsigned seed,
             double noise = 1.,
             double gain = 0.9,
             double lift = 0.02)
{
    std::mt19937 g(seed);
    std::uniform_real_distribution<double> u(-0.05, 0.05);
    Analysis a;
    a.n = n;
    a.log = log;
    a.threshold = 37;
    for (int c = 0; c < 3; ++c) {
        if (log) {
            a.lo[c] = -1.0899 + 0.01 * c;
            a.hi[c] = cineonCode(4.0 + c);
        } else {
            a.lo[c] = -0.013 * (c + 1);
            a.hi[c] = 1.2 + 0.1 * c;
        }
    }
    const std::size_t N = a.nodeCount();
    a.values.resize(3 * N);
    a.weights.resize(N);
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const std::size_t node = i + n * (j + std::size_t(n) * k);
                const int idx[3] = {i, j, k};
                for (int c = 0; c < 3; ++c) {
                    const double t = a.lo[c] + idx[c] * (a.hi[c] - a.lo[c]) / (n - 1);
                    const double lin = log ? cineonLin(t) : t;
                    const double y = gain * lin + lift + noise * u(g) * (lin > 0 ? lin : 0.01);
                    a.values[3 * node + c] = float(log ? cineonCode(y) : y);
                }
                a.weights[node] = (node % 3 == 0) ? 0.f : float(g() % 1000) * 0.37f;
            }
        }
    }

    return a;
}

void
checkCsp()
{
    // the linear round trip, exact
    for (int n : {2, 5, 17}) {
        const Analysis a = makeAnalysis(n, false, n);
        const std::string t = writeCsp(a, "round trip");
        CspImport r;
        const bool ok = readCsp(t, &r);
        CHECK(ok && r.fromPlugin && r.withWeights && !r.resampled, std::printf("linear n=%d: %s", n, r.error.c_str()));
        const Analysis& b = r.analysis;
        CHECK(b.n == n && !b.log && b.threshold == a.threshold, std::printf("linear n=%d: header", n));
        for (int c = 0; c < 3; ++c) {
            CHECK(b.lo[c] == a.lo[c] && b.hi[c] == a.hi[c], std::printf("linear n=%d: domain", n));
        }
        CHECK(b.weights == a.weights, std::printf("linear n=%d: weights", n));
        CHECK(b.values == a.values, std::printf("linear n=%d: values", n));
        std::string crlf;
        for (char ch : t) {
            if (ch == '\n') {
                crlf += '\r';
            }
            crlf += ch;
        }
        CspImport r2;
        CHECK(readCsp(crlf, &r2) && r2.withWeights && r2.analysis.values == a.values, std::printf("linear n=%d: CRLF", n));
    }
    // the log round trip, the values within float32 rounding
    {
        const Analysis a = makeAnalysis(9, true, 3);
        CspImport r;
        const bool ok = readCsp(writeCsp(a, "log"), &r);
        CHECK(ok && r.withWeights && r.analysis.log, std::printf("log: %s", r.error.c_str()));
        double worst = 0.;
        for (std::size_t i = 0; i < a.values.size() && i < r.analysis.values.size(); ++i) {
            worst = std::max(worst, std::fabs(double(r.analysis.values[i]) - a.values[i]) / std::max(1e-30, std::fabs(double(a.values[i]))));
        }
        CHECK(worst <= 2 * 5.96e-8, std::printf("log: values %g", worst));
        for (int c = 0; c < 3; ++c) {
            CHECK(r.analysis.lo[c] == a.lo[c] && r.analysis.hi[c] == a.hi[c], std::printf("log: domain"));
        }
        CHECK(r.analysis.weights == a.weights && r.analysis.threshold == a.threshold, std::printf("log: weights"));
    }
    // the METADATA block's constraints, with a hostile title
    for (bool log : {false, true}) {
        const Analysis a = makeAnalysis(32, log, 11);
        const std::string t = writeCsp(a, "  end metadata\ttitle\nwith newline \x01\xc3\xa9  ");
        std::istringstream is(t);
        std::string line;
        bool in = false, sawEnd = false;
        while ( std::getline(is, line) ) {
            if (line == "BEGIN METADATA") {
                in = true;
                continue;
            }
            if (line == "END METADATA") {
                sawEnd = true;
                break;
            }
            if (!in) {
                continue;
            }
            CHECK(!line.empty(), std::printf("a blank METADATA line"));
            if ( line.empty() ) {
                continue;
            }
            CHECK(line.front() != ' ' && line.back() != ' ' && line.back() != '\r', std::printf("spaces around '%s'", line.c_str()));
            std::string up;
            for (unsigned char ch : line) {
                CHECK(ch >= 0x20 && ch <= 0x7e, std::printf("a non-printable character"));
                up += char( std::toupper(ch) );
            }
            CHECK(up.rfind("BEGIN METADATA", 0) != 0 && up.rfind("END METADATA", 0) != 0, std::printf("a delimiter-like line '%s'", line.c_str()));
        }
        CHECK(sawEnd, std::printf("no END METADATA"));
    }
    // a damaged CRC: the plug-in's keys, unit weights, the threshold 0
    {
        const Analysis a = makeAnalysis(5, false, 4);
        std::string t = writeCsp(a, "x");
        const std::size_t p = t.find("MatchGrade.weights.begin\n") + 25;
        t[p] = (t[p] == 'A') ? 'B' : 'A';
        CspImport r;
        CHECK(readCsp(t, &r) && r.fromPlugin && !r.withWeights && r.analysis.threshold == 0 &&
              r.analysis.weights == std::vector<float>(125, 1.f) && r.analysis.values == a.values, std::printf("damaged CRC"));
    }
    // no METADATA block (another tool's file): linear, and log (resampled)
    for (bool log : {false, true}) {
        const Analysis a = makeAnalysis(9, log, 5);
        std::string t = writeCsp(a, "x");
        const std::size_t b = t.find("BEGIN METADATA"), e = t.find("END METADATA\n") + 13;
        t.erase(b, e - b);
        CspImport r;
        const bool ok = readCsp(t, &r);
        CHECK(ok && !r.fromPlugin && !r.withWeights && r.resampled == log && !r.analysis.log && r.analysis.threshold == 0,std::printf(
              "foreign %s: %s", log ? "log" : "linear", r.error.c_str()));
        if (ok && !log) {
            const Lut la(a), lb(r.analysis);
            double worst = 0.;
            std::mt19937 g(1);
            for (int s = 0; s < 20000; ++s) {
                double x[3], y[3], z[3];
                for (int c = 0; c < 3; ++c) {
                    x[c] = a.lo[c] + (a.hi[c] - a.lo[c]) * std::uniform_real_distribution<double>(0., 1.)(g);
                }
                la.apply(x, y);
                lb.apply(x, z);
                for (int c = 0; c < 3; ++c) {
                    worst = std::max(worst, std::fabs(y[c] - z[c]));
                }
            }
            CHECK(worst < 1e-6, std::printf("foreign linear: %g", worst));
        }
    }
    // a minimal file of another tool, and the refusals
    {
        const char* unit = "CSPLUTV100\n3D\n\nBEGIN METADATA\nAnother tool\nEND METADATA\n\n2\n0.0000000 1.0000000\n0.0 1.0\n2\n0 1\n0 1\n2\n0 1\n0 1\n\n2 2 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
        CspImport r;
        CHECK(readCsp(unit, &r) && !r.fromPlugin && r.analysis.n == 2, std::printf("a 2-cube: %s", r.error.c_str()));
        CspImport q;
        CHECK(!readCsp("CSPLUTV100\n1D\n", &q), std::printf("a 1D file accepted"));
        CHECK(!readCsp("CSPLUTV100\n3D\nBEGIN METADATA\nfoo\n", &q), std::printf("a block without its end accepted"));
        CHECK(!readCsp(std::string(unit).substr(0, std::strlen(unit) - 6), &q), std::printf("a truncated body accepted"));
    }
}

#ifdef MATCHGRADE_TEST_OCIO
void
writeText(const std::string& path,
          const std::string& t)
{
    std::ofstream(path, std::ios::binary) << t;
}

double
ocioMaxDiff(const std::string& path,
            const Lut& lut,
            const double lo[3],
            const double hi[3])
{
    OCIO::ConstConfigRcPtr cfg = OCIO::Config::CreateRaw();
    OCIO::FileTransformRcPtr ft = OCIO::FileTransform::Create();
    ft->setSrc( path.c_str() );
    ft->setInterpolation(OCIO::INTERP_LINEAR);
    OCIO::ConstCPUProcessorRcPtr p = cfg->getProcessor(ft)->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, OCIO::OPTIMIZATION_NONE);
    std::mt19937 g(7);
    double worst = 0.;
    for (int s = 0; s < 20000; ++s) {
        double x[3], y[3];
        float f[3];
        for (int c = 0; c < 3; ++c) {
            f[c] = float( lo[c] + (hi[c] - lo[c]) * std::uniform_real_distribution<double>(0., 1.)(g) );
            x[c] = f[c];
        }
        lut.apply(x, y);
        p->applyRGB(f);
        for (int c = 0; c < 3; ++c) {
            worst = std::max(worst, std::fabs(f[c] - y[c]));
        }
    }

    return worst;
}

void
checkOcio(const std::string& dir)
{
    for (bool log : {false, true}) {
        const Analysis a = makeAnalysis(17, log, 21);
        const Lut lut(a);
        double lo[3], hi[3];
        for (int c = 0; c < 3; ++c) {
            lo[c] = log ? cineonLin(a.lo[c]) : a.lo[c];
            hi[c] = log ? cineonLin(a.hi[c]) : a.hi[c];
        }
        // distinct names: OpenColorIO caches the files it read by path
        const std::string stem = dir + (log ? "/matchgrade-log" : "/matchgrade-lin");
        bool resampled = false;
        writeText(stem + ".csp", writeCsp(a, "ocio"));
        writeText(stem + ".cube", writeCube(a, "ocio", &resampled));
        CHECK(resampled == log, std::printf(".cube resampling flag"));
        try {
            const double dc = ocioMaxDiff(stem + ".csp", lut, lo, hi);
            const double du = ocioMaxDiff(stem + ".cube", lut, lo, hi);
            std::printf("OpenColorIO, %s: .csp %.3g, .cube %.3g\n", log ? "log" : "linear", dc, du);
            if (log) {
                // this random log table, measured with OpenColorIO 2.6.0: .csp 0.0151, .cube 0.401
                // (MatchGrade.md, section 11: the CSP reader's spline and pre-LUT resampling)
                CHECK(dc < 0.016 && du < 0.42, std::printf("OpenColorIO log: .csp %g, .cube %g", dc, du));
            } else {
                CHECK(dc < 1e-6 && du < 1e-6, std::printf("OpenColorIO linear: .csp %g, .cube %g", dc, du));
            }
        } catch (const OCIO::Exception& e) {
            CHECK(false, std::printf("OpenColorIO: %s", e.what()));
        }
    }
    // identity log tables over [0, 4] (MatchGrade.md, section 11): the .csp reader's error at
    // n = 8, 17 and 32, with bounds just above the figures measured with OpenColorIO 2.6.0
    const int idN[3] = {8, 17, 32};
    const double idBound[3] = {0.0089, 0.0022, 0.00065};
    for (int k = 0; k < 3; ++k) {
        const int n = idN[k];
        Analysis a;
        a.n = n;
        a.log = true;
        a.threshold = 0;
        for (int c = 0; c < 3; ++c) {
            a.lo[c] = cineonCode(0.);
            a.hi[c] = cineonCode(4.);
        }
        a.values.resize( 3 * a.nodeCount() );
        a.weights.assign(a.nodeCount(), 1.f);
        for (int kk = 0; kk < n; ++kk) {
            for (int j = 0; j < n; ++j) {
                for (int i = 0; i < n; ++i) {
                    const std::size_t node = i + n * (j + std::size_t(n) * kk);
                    const int idx[3] = {i, j, kk};
                    for (int c = 0; c < 3; ++c) {
                        a.values[3 * node + c] = float(a.lo[c] + idx[c] * (a.hi[c] - a.lo[c]) / (n - 1));
                    }
                }
            }
        }
        const double lo[3] = {0., 0., 0.}, hi[3] = {4., 4., 4.};
        const std::string path = dir + "/matchgrade-identity-" + std::to_string(n) + ".csp";
        writeText(path, writeCsp(a, "ocio"));
        try {
            const double dc = ocioMaxDiff(path, Lut(a), lo, hi);
            std::printf("OpenColorIO, identity log n = %d: .csp %.3g\n", n, dc);
            CHECK(dc < idBound[k], std::printf("OpenColorIO identity log n = %d: .csp %g", n, dc));
        } catch (const OCIO::Exception& e) {
            CHECK(false, std::printf("OpenColorIO: %s", e.what()));
        }
    }
    CDL cdl;
    const double s[3] = {1.1, 0.93, 1.02}, o[3] = {0.01, -0.02, 0.003}, p[3] = {0.53, 0.49, 0.38};
    for (int c = 0; c < 3; ++c) {
        cdl.slope[c] = s[c];
        cdl.offset[c] = o[c];
        cdl.power[c] = p[c];
    }
    cdl.saturation = 0.87;
    const char* ext[] = {"cc", "ccc", "cdl"};
    for (int k = 0; k < 3; ++k) {
        const std::string path = dir + "/grade." + ext[k];
        writeText( path, writeCdl( cdl, "grade", CdlFile(k) ) );
        try {
            for (int major : {1, 2}) {
                OCIO::ConfigRcPtr cfg = OCIO::Config::CreateRaw()->createEditableCopy();
                cfg->setMajorVersion(major);
                OCIO::FileTransformRcPtr ft = OCIO::FileTransform::Create();
                ft->setSrc( path.c_str() );
                if (k) {
                    ft->setCCCId("grade");
                }
                OCIO::ConstCPUProcessorRcPtr proc = cfg->getProcessor(ft)->getDefaultCPUProcessor();
                double worst = 0., worstPos = 0.;
                std::mt19937 g(3);
                for (int n = 0; n < 20000; ++n) {
                    double x[3], y[3];
                    float f[3];
                    for (int c = 0; c < 3; ++c) {
                        f[c] = float( std::uniform_real_distribution<double>(-0.2, 4.0)(g) );
                        x[c] = f[c];
                    }
                    cdl.apply(x, y);
                    proc->applyRGB(f);
                    bool pos = true;
                    for (int c = 0; c < 3; ++c) {
                        pos = pos && (cdl.slope[c] * x[c] + cdl.offset[c] >= 0);
                    }
                    for (int c = 0; c < 3; ++c) {
                        const double d = std::fabs(f[c] - y[c]) / std::max( 1., std::fabs(y[c]) );
                        worst = std::max(worst, d);
                        if (pos) {
                            worstPos = std::max(worstPos, d);
                        }
                    }
                }
                std::printf("OpenColorIO v%d, .%s: %.3g (%.3g where s x + o >= 0)\n", major, ext[k], worst, worstPos);
                // measured with OpenColorIO 2.6.0: 2.12e-7 (v1), 7.08e-6 where s x + o >= 0 (v2)
                CHECK(major == 2 ? worstPos < 7.5e-6 : worst < 2.5e-7, std::printf("OpenColorIO v%d .%s: %g (%g where s x + o >= 0)", major, ext[k], worst, worstPos));
            }
        } catch (const OCIO::Exception& e) {
            CHECK(false, std::printf("OpenColorIO .%s: %s", ext[k], e.what()));
        }
    }
}
#endif // MATCHGRADE_TEST_OCIO

// Auto Detect's samples: the first frame linear-uniform over [0, 1], the next two uniform in code
// over the whole Cineon range (the reference frames of the probe "f1 lin01, f2 f3 code-full"),
// recorded frame by frame through endReferenceFrame, as the plug-in's analyses do: Samples is
// GradedSamples (Match Graded Source) or ClipSamples (the Source of Match Different Clip). With
// emptyFirst, a first frame that gives no samples comes before them: the next frame counts as the
// first.
template <class Samples>
void
checkAutoDetectFrames(const char* task,
                      bool emptyFirst)
{
    const int count = 128 * 128;
    Samples s;
    if (emptyFirst) {
        endReferenceFrame(&s);
    }
    std::size_t firstFrameSize = 0;
    for (int frame = 0; frame < 3; ++frame) {
        for (int i = 0; i < count; ++i) {
            const double t = double(i) / (count - 1);
            const float v = float( (frame == 0) ? t : cineonLin(t) );
            s.domain.insert(s.domain.end(), {v, v, v});
        }
        if (frame == 0) {
            firstFrameSize = s.domain.size();
        }
        endReferenceFrame(&s);
    }
    const std::size_t n = autoDetectSampleCount(s);
    const bool log = autoDetectLog( std::vector<float>(s.domain.begin(), s.domain.begin() + n) );
    const char* after = emptyFirst ? " after an empty one" : "";
#ifdef MATCHGRADE_NX_COMPAT
    CHECK(n == firstFrameSize && !log, std::printf("Auto Detect, %s, first frame%s: %zu samples, log %d", task, after, n, int(log)));
#else
    (void)firstFrameSize;
    CHECK(n == s.domain.size() && log, std::printf("Auto Detect, %s, pooled frames%s: %zu samples, log %d", task, after, n, int(log)));
#endif
}
} // namespace

int
main(int argc,
     char** argv)
{
    checkBases();
    checkCsp();
    for (const bool emptyFirst : {false, true}) {
        checkAutoDetectFrames<GradedSamples>("Match Graded Source", emptyFirst);
        checkAutoDetectFrames<ClipSamples>("Match Different Clip", emptyFirst);
    }
#ifdef MATCHGRADE_TEST_OCIO
    checkOcio(argc > 1 ? argv[1] : ".");
#else
    (void)argc;
    (void)argv;
    std::printf("OpenColorIO comparisons: not built (no OpenColorIO)\n");
#endif
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);

    return failures != 0;
}
