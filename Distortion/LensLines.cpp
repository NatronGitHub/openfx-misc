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
 * The text of LensDistortion's lines (LensLines.h):
 *   1 F 12 H 3 404 800 704 820 1004 808.5 D 4 ... F 40 H 5 ...
 * the version of the format, then for each frame, F and its time, and for each of its lines, H (by hand) or D
 * (detected), the number of points and their coordinates.
 */

#include "LensLines.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <utility>

namespace LensLines {
namespace {
constexpr int kVersion = 1;
constexpr int kDecimals = 3;

// Fixed notation, without the trailing zeros
std::string
numberToString(double v)
{
    std::ostringstream os;

    os.imbue( std::locale::classic() );
    os.precision(kDecimals);
    os << std::fixed << v;
    std::string s = os.str();
    s.erase(s.find_last_not_of('0') + 1);
    if (s.back() == '.') {
        s.pop_back();
    }

    return (s == "-0") ? "0" : s;
}

// A finite number, up to a space or the end: the streams would read 1.2.3 as 1.2 and .3
template <class T>
bool
readNumber(std::istream& in,
           T* v)
{
    if ( !(in >> *v) || !std::isfinite( static_cast<double>(*v) ) ) { // some libraries read an overflow as infinity
        return false;
    }

    return in.eof() || (in.peek() == ' ') || (in.peek() == std::istream::traits_type::eof());
}

// What follows the version
bool
readLines(std::istream& in,
          Lines* lines)
{
    bool hasTime = false;
    double time = 0.;
    char tag = 0;

    while (in >> tag) {
        if (tag == 'F') {
            if ( !readNumber(in, &time) ) {
                return false;
            }
            hasTime = true;
            continue;
        }
        int count = 0;
        if ( !hasTime || ( (tag != 'H') && (tag != 'D') ) || !readNumber(in, &count) || (count < 1) ) {
            return false;
        }
        Line line;
        line.time = time;
        line.detected = (tag == 'D');
        // no reserve(count): a damaged count must not allocate more than the text holds
        for (int i = 0; i < count; ++i) {
            OfxPointD p = {0., 0.};
            if ( !readNumber(in, &p.x) || !readNumber(in, &p.y) ) {
                return false;
            }
            line.points.push_back(p);
        }
        lines->push_back( std::move(line) );
    }

    return in.eof();
}
} // namespace

ParseStatus
parse(const std::string& text,
      Lines* lines)
{
    lines->clear();
    if ( text.empty() ) {
        return ParseStatus::eOk;
    }
    std::istringstream in(text);
    in.imbue( std::locale::classic() );
    int version = 0;
    if ( !readNumber(in, &version) || (version < 1) ) {
        return ParseStatus::eDamaged;
    }
    if (version > kVersion) {
        return ParseStatus::eNewerFormat;
    }
    // only decimal notation: some libraries also read nan, inf, hexadecimal and exponents
    Lines read;
    if ( (text.find_first_not_of("0123456789.- FHD") != std::string::npos) || !readLines(in, &read) ) {
        return ParseStatus::eDamaged;
    }
    lines->swap(read);

    return ParseStatus::eOk;
}

std::string
format(const Lines& lines)
{
    std::string s;
    std::string frame; // of the last line written

    for (const Line& line : lines) {
        // parse() refuses a line without points, or with a number that isn't finite: it would lose the other lines too
        const bool valid = std::isfinite(line.time) && !line.points.empty() &&
                           std::all_of(line.points.begin(), line.points.end(), [](const OfxPointD& p) {
            return std::isfinite(p.x) && std::isfinite(p.y);
        });
        if (!valid) {
            continue;
        }
        if ( s.empty() ) {
            s = std::to_string(kVersion);
        }
        const std::string time = numberToString(line.time);
        if (time != frame) {
            s += " F " + time;
            frame = time;
        }
        s += (line.detected ? " D " : " H ") + std::to_string( line.points.size() );
        for (const OfxPointD& p : line.points) {
            s += ' ' + numberToString(p.x) + ' ' + numberToString(p.y);
        }
    }

    return s;
}
} // namespace LensLines
