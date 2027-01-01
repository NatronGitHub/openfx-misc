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

// functional_lensdistortion_lines: the text of the lines of LensDistortion's analysis (Distortion/LensLines.h), with no
// host: the text is what projects save, so it must read back the same in any locale, and a damaged one must be
// refused without a crash.
//
// Prints one line per failed check, then the summary line, and exits with 0 if all passed.

#include <clocale>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <random>
#include <string>

#include "SxCheck.h"

#include "Distortion/LensLines.h"

namespace {
using namespace LensLines;
using SxCheck::check;

// Lines on two frames, one of them fractional, by hand and detected, with negative and fractional positions
const Lines kLines = {
    {12., false, {{404., 800.}, {704., 820.}, {1004., 808.5}}},
    {12., true, {{-0.125, 0.}, {1919.999, 1079.001}}},
    {-3.5, false, {{1., 2.}}},
};
const char* const kText = "1 F 12 H 3 404 800 704 820 1004 808.5 D 2 -0.125 0 1919.999 1079.001 F -3.5 H 1 1 2";

bool
isSame(const Lines& a,
       const Lines& b,
       double tolerance = 0.)
{
    if ( a.size() != b.size() ) {
        return false;
    }
    for (std::size_t l = 0; l < a.size(); ++l) {
        if ( (std::fabs(a[l].time - b[l].time) > tolerance) || (a[l].detected != b[l].detected) ||
             ( a[l].points.size() != b[l].points.size() ) ) {
            return false;
        }
        for (std::size_t i = 0; i < a[l].points.size(); ++i) {
            const OfxPointD& p = a[l].points[i];
            const OfxPointD& q = b[l].points[i];
            if ( (std::fabs(p.x - q.x) > tolerance) || (std::fabs(p.y - q.y) > tolerance) ) {
                return false;
            }
        }
    }

    return true;
}

ParseStatus
statusOf(const std::string& text)
{
    Lines lines = kLines;
    const ParseStatus status = parse(text, &lines);

    check(status == ParseStatus::eOk || lines.empty(), "no lines from a refused text");

    return status;
}

void
testRoundTrip(const std::string& locale)
{
    Lines lines;

    check(format(kLines) == kText, locale + ": the text");
    check(parse(kText, &lines) == ParseStatus::eOk && isSame(lines, kLines), locale + ": the lines");
}

// A decimal comma and a thousands separator, for the C++ streams
class CommaPunctuation
    : public std::numpunct<char>
{
protected:
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};

// The host's locale, in C and in C++, changes neither the text nor how it is read
void
testLocales()
{
    testRoundTrip("the C locale");
    const std::locale old = std::locale::global( std::locale(std::locale::classic(), new CommaPunctuation) );
    testRoundTrip("a C++ locale with a decimal comma");
    std::locale::global(old);
    for (const char* name : {"de_DE.UTF-8", "fr_FR.UTF-8", "German_Germany.1252"}) { // those that the system has
        if ( std::setlocale(LC_ALL, name) ) {
            testRoundTrip(name);
        }
    }
    std::setlocale(LC_ALL, "C");
}

// What the text doesn't keep: more than 3 decimals, and lines that it could not be read back with
void
testFormat()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    Lines lines;

    check(format(lines).empty(), "no lines, no text");
    check(parse("", &lines) == ParseStatus::eOk && lines.empty(), "no text, no lines");
    check(format({{1., false, {{1. / 3., -0.0001}, {99.9996, 1e6}}}}) == "1 F 1 H 2 0.333 0 100 1000000",
          "3 decimals, no -0, no exponent");
    check(format({{1., false, {}}, {nan, false, {{1., 1.}}}, {1., false, {{1., nan}}},
                  {1., true, {{infinity, 1.}}}}).empty(),
          "a line without points, or with a number that isn't finite, is left out");
    check(format({{1., false, {{1., 1.}}}, {2., false, {}}, {1., true, {{2., 2.}}}}) == "1 F 1 H 1 1 1 D 1 2 2",
          "without the frame of a line left out");

    std::mt19937 random(1);
    for (int i = 0; i < 40; ++i) { // as many points as on a detected chart
        Line line;
        line.time = i / 10;
        for (int k = 0; k < 20; ++k) {
            line.points.push_back({random() / 1e6, random() / -1e6});
        }
        lines.push_back(line);
    }
    Lines read;
    check(parse(format(lines), &read) == ParseStatus::eOk && isSame(read, lines, 0.000501),
          "800 points, to half a thousandth");
    check(format(read) == format(lines), "the text of what was read is the same");
}

// Damaged texts are refused, and one of a later version is told apart
void
testDamaged()
{
    for (const char* text : {
        " ", "x", "0", "-1 F 1 H 1 1 1", "F 1 H 1 1 1", "99999999999", // the version
        "1 H 1 1 1", "1 F", "1 F H 1 1 1", "1 X 1 1 1", "1 F 1 h 1 1 1", // the frame and the kind
        "1 F 1 H", "1 F 1 H 0", "1 F 1 H -1 1 1", "1 F 1 H 1.5 1 1", "1 F 1 H 2 1 1", "1 F 1 H 1 1",
        "1 F 1 H 1 1 1 1", // the count
        "1 F 1 H 2 1 1 F 2", "1 F 1 H 2000000000 1 1", "1 F 1 H 99999999999999999999 1 1",
        "1 F 1 H 1 nan 1", "1 F 1 H 1 1 inf", "1 F nan H 1 1 1", "1 F 1 H 1 0x10 1", "1 F 1 H 1 1e3 1", // the numbers
        "1 F 1 H 1 1,5 1", "1 F 1 H 1 1.2.3 1", "1 F 1 H 1 - 1", "1 F 1 H 1 1-1 1", "1 F 1 H 1 1D 1",
        "1 F 1 H 1.5 1", "1 F 1 H 1 1.2.3", "1 F 1 H 1 1-1", "1.5 F 1 H 1 1 1", // split in two, they would be accepted
    }) {
        check(statusOf(text) == ParseStatus::eDamaged, std::string("damaged: \"") + text + '"');
    }
    check(statusOf("1 F 1 H 1 1" + std::string(400, '0') + " 1") == ParseStatus::eDamaged, "a number beyond a double");
    check(statusOf(std::string("1 F 1 H 1 1 1\0", 14)) == ParseStatus::eDamaged, "a null character");
    check(statusOf("2 F 1 H 1 1 1") == ParseStatus::eNewerFormat, "version 2");
    check(statusOf("12 {anything}") == ParseStatus::eNewerFormat, "version 12, with another syntax");

    // cut anywhere, or with any character replaced: no crash, and a text that is accepted still has a meaning
    const std::string text = kText;
    for (std::size_t i = 0; i < text.size(); ++i) {
        for (const char* c : {"", " ", "9", "-", ".", "F", "H", "D", "\n", "\xff"}) {
            for (const std::string& damaged : {text.substr(0, i) + c, text.substr(0, i) + c + text.substr(i + 1)}) {
                Lines lines, again;
                if (parse(damaged, &lines) == ParseStatus::eOk) {
                    check(parse(format(lines), &again) == ParseStatus::eOk && isSame(lines, again, 0.000501),
                          "accepted: \"" + damaged + '"');
                } else {
                    check(lines.empty(), "refused: \"" + damaged + '"');
                }
            }
        }
    }
}
} // namespace

int
main()
{
    testLocales();
    testFormat();
    testDamaged();

    return SxCheck::summary("functional_lensdistortion_lines");
}
