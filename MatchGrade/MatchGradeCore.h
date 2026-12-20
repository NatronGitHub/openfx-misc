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
 * MatchGrade's computations, independent of OpenFX (MatchGrade.md): the Cineon pre-LUT (section 3),
 * the application of a table (section 4) and of a CDL (section 4.5), the analysis of Match Graded
 * Source (section 5), Auto Detect (section 7) and the CDL fit (section 8).
 */

#ifndef openfx_misc_MatchGradeCore_h
#define openfx_misc_MatchGradeCore_h

#include <cstddef>
#include <string>
#include <vector>

#include "MatchGradeAnalysis.h"

namespace MatchGrade {

// The Cineon log pre-LUT (MatchGrade.md, section 3): code values v (code / 1023), black 95,
// white 685, 0.002 density per code value, negative gamma 0.6.
double cineonLin(double v);
// Its inverse, the argument of the logarithm clamped at 1e-6.
double cineonCode(double x);

// The Rec. 709 luma of the CDL saturation and of the alignment.
constexpr double kLumaR = 0.2126;
constexpr double kLumaG = 0.7152;
constexpr double kLumaB = 0.0722;

// A stored analysis, ready to apply (MatchGrade.md, sections 4.1 and 4.2).
class Lut
{
public:
    explicit Lut(const Analysis& a); // a must not be empty

    // y = the grade of x, in linear values. A non-finite x gives NaN in all three channels.
    void apply(const double x[3], double y[3]) const;

private:
    // The interpolation inside the linear domain.
    void interpolate(const double x[3], double y[3]) const;
    // The cell i and fraction f of x in each channel (f not clamped).
    void cells(const double x[3], int i[3], double f[3]) const;
    // The trilinear interpolation in the cells i at the fractions f.
    void interpolateCells(const int i[3], const double f[3], double y[3]) const;

    int _n;
    bool _log;
    double _lo[3], _hi[3];     // the domain, in the pre-LUT's units
    double _dlo[3], _dhi[3];   // the domain, in linear values
    std::vector<double> _pos[3]; // log: the linear positions of the nodes, per channel
    std::vector<double> _v;    // 3 n^3 node values, in linear values
};

// The four CDL terms (MatchGrade.md, section 4.5).
struct CDL
{
    double slope[3] = {1., 1., 1.};
    double offset[3] = {0., 0., 0.};
    double power[3] = {1., 1., 1.};
    double saturation = 1.;

    void apply(const double x[3], double y[3]) const;
};

// The samples of an analysis of Match Graded Source (MatchGrade.md, section 5.1), pooled over the
// reference frames, in linear values.
struct GradedSamples
{
    // Every Source colour that is finite in its three channels, masked-out pixels included: the
    // samples of the domain (section 5.2) and of Auto Detect (section 7).
    std::vector<float> domain;
    // The pairs: Source then Target colour, the pixels that the mask selects, finite in both.
    std::vector<float> pairs;
    // The pixel count of the Source's region of definition on the first reference frame (5.4).
    std::size_t firstFramePixels = 0;
    // The size of domain after the first reference frame that gave samples (3 per sample).
    std::size_t firstFrameDomain = 0;
};

// Ends one reference frame of samples (after its pixels are added): records firstFrameDomain once
// the first frame that gives domain samples is in. The ClipSamples overload serves the Source of
// Match Different Clip.
void endReferenceFrame(GradedSamples* samples);

// The number of floats at the start of samples.domain that Auto Detect reads (MatchGrade.md,
// section 7): all of them, the reference frames pooled.
std::size_t autoDetectSampleCount(const GradedSamples& samples);

// Auto Detect (MatchGrade.md, section 7): true for the log pre-LUT. colours: 3 per sample.
bool autoDetectLog(const std::vector<float>& colours);
// Its score d (for the tests); returns false for the cases that are Linear without a score.
bool autoDetectScore(const std::vector<float>& colours, double* d);

// The analysis of Match Graded Source (MatchGrade.md, sections 5.2 to 5.5). samples.pairs must not
// be empty. trusted, if not NULL, receives the number of trusted nodes.
Analysis analyzeGraded(const GradedSamples& samples, int n, bool log, std::size_t* trusted);

// The working spaces of Match Different Clip (MatchGrade.md, section 6.2).
enum class Colourspace
{
    eRGB = 0,
    eYUV,
    eLAB,
};

// One clip's samples for Match Different Clip (MatchGrade.md, section 6.1), pooled over its
// reference frames, in linear values: 3 per sample.
struct ClipSamples
{
    std::vector<float> domain;   // the finite colours, masked-out pixels included
    std::vector<float> selected; // the finite colours that the mask selects
    // The size of domain after the first reference frame that gave samples (3 per sample).
    std::size_t firstFrameDomain = 0;
};

// The same for one clip of Match Different Clip (the Source's samples feed Auto Detect).
void endReferenceFrame(ClipSamples* samples);
std::size_t autoDetectSampleCount(const ClipSamples& samples);

struct DifferentSamples
{
    ClipSamples source;
    ClipSamples target;
    std::size_t firstFramePixels = 0; // the Source's, on its first reference frame
};

// The basis E_k of iteration k >= 1 (MatchGrade.md, section 6.4): E[r][c], row r.
void basis(int k, double E[3][3]);

// Match Different Clip (MatchGrade.md, section 6). Both selections must be non-empty.
Analysis analyzeDifferent(const DifferentSamples& samples, int n, bool log, Colourspace space, int iterations,
                          std::size_t* trusted);

// The identity table on the Source's domain, with the Source's weights: the analysis of an empty
// Match Different Clip selection (section 6.6).
Analysis identityDifferent(const DifferentSamples& samples, int n, bool log);

// The working-space conversions (section 6.2), for the tests.
void toWorkingSpace(Colourspace space, const double rgb[3], double out[3]);
void fromWorkingSpace(Colourspace space, const double in[3], double rgb[3]);

// The stored domain of a clip (sections 5.2, 6.1 and 12.1): the per-channel extremes of its finite
// colours (3 per sample), in the pre-LUT's units; a constant channel gets a domain 0.002 wide.
void clipDomain(const std::vector<float>& colours, bool log, double lo[3], double hi[3]);

// The trust threshold (section 5.4).
std::uint32_t trustThreshold(std::size_t pixels, int n);

// The fill of the untrusted nodes (section 5.5): offsets holds 3 n^3 offsets L - P, those of the
// untrusted nodes are replaced. trusted: n^3 flags.
void fillOffsets(int n, const std::vector<char>& trusted, std::vector<double>* offsets);

// The CDL fit (MatchGrade.md, section 8), on the trusted nodes of a: the terms whose lock is set
// keep their values in cdl; the others are fitted. error receives cdlError.
struct CDLLocks
{
    bool slope = false;
    bool offset = false;
    bool power = false;
    bool saturation = false;
};
void fitCDL(const Analysis& a, const CDLLocks& locks, CDL* cdl, double error[3]);

// The status line after a successful analysis.
std::string analysisSummary(const char* task, const Analysis& a, std::size_t trusted);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeCore_h
