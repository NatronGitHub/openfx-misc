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
 * MatchGrade's stored analysis: the block of MatchGrade.md, section 3, its CRC-32 and its base64
 * form, and the length walk of the Pitié transport tail of section 12.5.
 */

#include "MatchGradeAnalysis.h"
#include "MatchGradeUtil.h"

#include <array>
#include <cmath>
#include <cstring>

namespace MatchGrade {

namespace {

constexpr char kMagic[4] = {'M', 'G', 'R', 'D'};
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kFlagLog = 1u;
constexpr std::uint32_t kFlagTransport = 2u;
constexpr std::size_t kHeaderSize = 68; // magic, version, n, flags, threshold, 6 float64

std::array<std::uint32_t, 256>
makeCrcTable()
{
    std::array<std::uint32_t, 256> t{};
    for (std::uint32_t i = 0; i < 256; ++i) {
        std::uint32_t c = i;
        for (int k = 0; k < 8; ++k) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        t[i] = c;
    }
    return t;
}

// The length of the transport tail of section 12.5 that starts at p (its CRC included), or 0 if
// [p, end) does not hold a well-formed tail.
std::size_t
transportTailLength(const unsigned char* p, const unsigned char* end)
{
    const unsigned char* q = p;
    auto avail = [&](std::size_t k) { return static_cast<std::size_t>(end - q) >= k; };
    if ( !avail(8) ) {
        return 0;
    }
    const std::uint32_t space = getU32(q);
    const std::uint32_t iters = getU32(q + 4);
    q += 8;
    if (space > 1 || iters > 1000000u) {
        return 0;
    }
    for (std::uint32_t it = 0; it < iters; ++it) {
        if ( !avail(16) ) {
            return 0;
        }
        const std::uint64_t kax = getU32(q);
        const std::uint64_t nb = getU32(q + 4);
        q += 16; // K_ax, N_b, rho
        if (kax == 0 || nb < 2 || kax > 1024 || nb > (1u << 20)) {
            return 0;
        }
        const std::uint64_t doubles = 3 * kax + 2 * kax + kax * nb;
        if ( !avail(doubles * 8) ) {
            return 0;
        }
        q += doubles * 8;
    }
    if ( !avail(4) ) {
        return 0;
    }
    q += 4;
    return static_cast<std::size_t>(q - p);
}

} // namespace

std::uint32_t
crc32(const unsigned char* data,
      std::size_t size,
      std::uint32_t crc)
{
    static const std::array<std::uint32_t, 256> table = makeCrcTable();
    std::uint32_t c = crc ^ 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i) {
        c = table[(c ^ data[i]) & 0xFFu] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFu;
}

std::string
base64Encode(const unsigned char* data,
             std::size_t size)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve( (size + 2) / 3 * 4 );
    std::size_t i = 0;
    for (; i + 2 < size; i += 3) {
        const std::uint32_t v = (static_cast<std::uint32_t>(data[i]) << 16) | (static_cast<std::uint32_t>(data[i + 1]) << 8) | data[i + 2];
        out += alphabet[(v >> 18) & 63];
        out += alphabet[(v >> 12) & 63];
        out += alphabet[(v >> 6) & 63];
        out += alphabet[v & 63];
    }
    if (i < size) {
        std::uint32_t v = static_cast<std::uint32_t>(data[i]) << 16;
        if (i + 1 < size) {
            v |= static_cast<std::uint32_t>(data[i + 1]) << 8;
        }
        out += alphabet[(v >> 18) & 63];
        out += alphabet[(v >> 12) & 63];
        out += (i + 1 < size) ? alphabet[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

bool
base64Decode(const std::string& text,
             std::vector<unsigned char>* out)
{
    out->clear();
    std::uint32_t acc = 0;
    int bits = 0;
    int pad = 0;
    for (char ch : text) {
        int v;
        if (ch >= 'A' && ch <= 'Z') {
            v = ch - 'A';
        } else if (ch >= 'a' && ch <= 'z') {
            v = ch - 'a' + 26;
        } else if (ch >= '0' && ch <= '9') {
            v = ch - '0' + 52;
        } else if (ch == '+') {
            v = 62;
        } else if (ch == '/') {
            v = 63;
        } else if (ch == '=') {
            ++pad;
            continue;
        } else if (ch == '\n' || ch == '\r' || ch == ' ' || ch == '\t') {
            continue;
        } else {
            return false;
        }
        if (pad) {
            return false; // data after the padding
        }
        acc = (acc << 6) | static_cast<std::uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out->push_back( static_cast<unsigned char>( (acc >> bits) & 0xFFu ) );
        }
    }
    return pad <= 2;
}

std::vector<unsigned char>
serialize(const Analysis& a)
{
    std::vector<unsigned char> b;
    if ( a.empty() ) {
        return b;
    }
    const std::size_t nodes = a.nodeCount();
    b.reserve(kHeaderSize + 16 * nodes + 4 + a.transport.size() + 4);
    b.insert(b.end(), kMagic, kMagic + 4);
    putU32(&b, kVersion);
    putU32(&b, static_cast<std::uint32_t>(a.n));
    putU32(&b, (a.log ? kFlagLog : 0u) | (a.transport.empty() ? 0u : kFlagTransport));
    putU32(&b, a.threshold);
    for (int c = 0; c < 3; ++c) {
        putF64(&b, a.lo[c]);
    }
    for (int c = 0; c < 3; ++c) {
        putF64(&b, a.hi[c]);
    }
    for (std::size_t i = 0; i < 3 * nodes; ++i) {
        putF32(&b, a.values[i]);
    }
    for (std::size_t i = 0; i < nodes; ++i) {
        putF32(&b, a.weights[i]);
    }
    putU32( &b, crc32( b.data(), b.size() ) );
    if ( !a.transport.empty() ) {
        const std::size_t start = b.size();
        b.insert( b.end(), a.transport.begin(), a.transport.end() );
        putU32( &b, crc32(b.data() + start, b.size() - start) );
    }
    return b;
}

ParseStatus
parse(const unsigned char* data,
      std::size_t size,
      Analysis* out)
{
    *out = Analysis();
    if (size == 0) {
        return ParseStatus::eEmpty;
    }
    if ( size < kHeaderSize || std::memcmp(data, kMagic, 4) != 0 ) {
        return ParseStatus::eBadMagic;
    }
    if (getU32(data + 4) != kVersion) {
        return ParseStatus::eBadVersion;
    }
    const std::uint32_t n = getU32(data + 8);
    const std::uint32_t flags = getU32(data + 12);
    if ( n < static_cast<std::uint32_t>(kLutResMin) || n > static_cast<std::uint32_t>(kLutResMax) ||
         (flags & ~(kFlagLog | kFlagTransport)) != 0 ) {
        return ParseStatus::eBadValue;
    }
    const std::size_t nodes = static_cast<std::size_t>(n) * n * n;
    const std::size_t mainSize = kHeaderSize + 16 * nodes + 4;
    if (size < mainSize) {
        return ParseStatus::eBadSize;
    }
    std::size_t tailSize = 0;
    if (flags & kFlagTransport) {
        tailSize = transportTailLength(data + mainSize, data + size);
        if (tailSize == 0) {
            return ParseStatus::eBadSize;
        }
    }
    if (size != mainSize + tailSize) {
        return ParseStatus::eBadSize;
    }
    if ( crc32(data, mainSize - 4) != getU32(data + mainSize - 4) ) {
        return ParseStatus::eBadCRC;
    }
    if ( tailSize && crc32(data + mainSize, tailSize - 4) != getU32(data + size - 4) ) {
        return ParseStatus::eBadCRC;
    }
    Analysis a;
    a.n = static_cast<int>(n);
    a.log = (flags & kFlagLog) != 0;
    a.threshold = getU32(data + 16);
    for (int c = 0; c < 3; ++c) {
        a.lo[c] = getF64(data + 20 + 8 * c);
        a.hi[c] = getF64(data + 44 + 8 * c);
#ifdef MATCHGRADE_NX_COMPAT
        // MatchGrade-compat.md, section 2.6: an infinite Source sample makes the domain infinite,
        // and the table that it gives is rendered (as NaN), so only a NaN domain is refused
        if ( std::isnan(a.lo[c]) || std::isnan(a.hi[c]) || !(a.lo[c] < a.hi[c]) ) {
            return ParseStatus::eBadValue;
        }
#else
        // an empty domain (lo == hi) would divide by zero in every cell lookup
        if ( !std::isfinite(a.lo[c]) || !std::isfinite(a.hi[c]) || !(a.lo[c] < a.hi[c]) ) {
            return ParseStatus::eBadValue;
        }
#endif
    }
    a.values.resize(3 * nodes);
    a.weights.resize(nodes);
    const unsigned char* p = data + kHeaderSize;
    for (std::size_t i = 0; i < 3 * nodes; ++i, p += 4) {
        a.values[i] = getF32(p);
    }
    for (std::size_t i = 0; i < nodes; ++i, p += 4) {
        a.weights[i] = getF32(p);
    }
    if (tailSize) {
        a.transport.assign(data + mainSize, data + mainSize + tailSize - 4);
    }
    *out = std::move(a);
    return ParseStatus::eOK;
}

const char*
parseStatusMessage(ParseStatus s)
{
    switch (s) {
    case ParseStatus::eOK:
    case ParseStatus::eEmpty:
        return "";
    case ParseStatus::eBadMagic:
        return "The stored analysis is not a MatchGrade analysis, and is ignored.";
    case ParseStatus::eBadVersion:
        return "The stored analysis has an unknown format version, and is ignored.";
    case ParseStatus::eBadSize:
        return "The stored analysis has the wrong size for its LUT Resolution, and is ignored.";
    case ParseStatus::eBadCRC:
        return "The stored analysis fails its checksum, and is ignored.";
    case ParseStatus::eBadValue:
        return "The stored analysis holds invalid values, and is ignored.";
    }
    return "";
}

} // namespace MatchGrade
