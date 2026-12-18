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
 * MatchGrade's stored analysis (MatchGrade.md, section 3): the table of n^3 nodes, their weights,
 * the domain, the trust threshold and the log flag, and its little-endian block with a CRC-32,
 * stored in a Bytes parameter or, on hosts without one, in base64 in a hidden string parameter.
 */

#ifndef openfx_misc_MatchGradeAnalysis_h
#define openfx_misc_MatchGradeAnalysis_h

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace MatchGrade {

// The limits of LUT Resolution (the appendix of MatchGrade.md).
constexpr int kLutResMin = 2;
constexpr int kLutResMax = 128;

// The analysis that the render applies (MatchGrade.md, section 3). An empty Analysis (n == 0) is
// "never analysed": the render applies the identity grade (section 4.4).
struct Analysis
{
    int n = 0;               // nodes per axis
    bool log = false;        // the log flag: domain and node values are Cineon code values
    std::uint32_t threshold = 0; // the trust threshold tau (section 5.4)
    double lo[3] = {0., 0., 0.}; // the domain's lower end, per channel
    double hi[3] = {1., 1., 1.}; // the domain's upper end, per channel
    std::vector<float> values;   // 3 n^3 node values, node (i, j, k) at entry i + n j + n^2 k, red fastest
    std::vector<float> weights;  // n^3 node weights, same order
    std::vector<unsigned char> transport; // the Pitié transport that follows the CRC (section 12.5), or empty

    bool empty() const { return n == 0; }
    std::size_t nodeCount() const { return static_cast<std::size_t>(n) * n * n; }
};

// The CRC-32 of zlib and PNG (reflected polynomial 0xEDB88320, initial value and final
// exclusive-or 0xFFFFFFFF): crc32("123456789") is 0xCBF43926.
std::uint32_t crc32(const unsigned char* data, std::size_t size, std::uint32_t crc = 0);

// Base64 with the standard alphabet of RFC 4648, with padding and no line breaks.
std::string base64Encode(const unsigned char* data, std::size_t size);
// Returns false if text is not valid base64 (line breaks and spaces are skipped).
bool base64Decode(const std::string& text, std::vector<unsigned char>* out);

// The block of section 3.
std::vector<unsigned char> serialize(const Analysis& a);
// The reasons a block is refused (section 3).
enum class ParseStatus
{
    eOK,
    eEmpty,       // never analysed
    eBadMagic,
    eBadVersion,
    eBadSize,
    eBadCRC,
    eBadValue,    // n out of range, a non-finite domain, unknown flags
};
ParseStatus parse(const unsigned char* data, std::size_t size, Analysis* out);
const char* parseStatusMessage(ParseStatus s);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeAnalysis_h
