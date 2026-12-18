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
 * MatchGrade's files (MatchGrade.md, section 11).
 */

#include "MatchGradeExport.h"
#include "MatchGradeUtil.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <locale>
#include <sstream>
#include <vector>

namespace MatchGrade {

namespace {

constexpr int kCspPointsPerCell = 16; // the log pre-LUT's points per cell (section 11)
constexpr std::size_t kBase64Columns = 76;
const char* const kKeyPrefix = "MatchGrade.";

// A stream that writes numbers as %.9g in the C locale, whatever the global locale.
struct NumberStream
    : std::ostringstream
{
    NumberStream()
    {
        imbue( std::locale::classic() );
        precision(9);
    }
};

std::string
upper(std::string s)
{
    for (char& c : s) {
        if ( (c >= 'a') && (c <= 'z') ) {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }

    return s;
}

std::string
trim(const std::string& s)
{
    const char* const ws = " \t\r\n\f\v";
    const std::size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) {
        return std::string();
    }
    const std::size_t e = s.find_last_not_of(ws);

    return s.substr(b, e - b + 1);
}

bool
startsWith(const std::string& s,
           const char* prefix)
{
    return s.compare( 0, std::strlen(prefix), prefix ) == 0;
}

// The linear position of node i of channel c, as Lut computes it (sections 4.1 and 4.2).
double
position(const Analysis& a,
         int c,
         int i)
{
    if ( !a.log && (i == a.n - 1) ) {
        return a.hi[c]; // Lut's linear domain ends at hi
    }
    const double v = a.lo[c] + i * (a.hi[c] - a.lo[c]) / (a.n - 1);

    return a.log ? cineonLin(v) : v;
}

// Node values in linear values, as Lut linearises them (section 4.2).
double
linearValue(const Analysis& a,
            std::size_t i)
{
    return a.log ? cineonLin(a.values[i]) : a.values[i];
}

// The little-endian float32 bytes of the weights.
std::vector<unsigned char>
weightBytes(const std::vector<float>& w)
{
    std::vector<unsigned char> b;
    b.reserve(4 * w.size() );
    for (float f : w) {
        putF32(&b, f);
    }

    return b;
}

void
writeTriple(std::ostream& os,
            const double v[3],
            int precision)
{
    const std::streamsize old = os.precision(precision);
    os << v[0] << ' ' << v[1] << ' ' << v[2];
    os.precision(old);
}

// Parses exactly k finite numbers from s, in the C locale.
bool
parseNumbers(const std::string& s,
             int k,
             double* v)
{
    std::istringstream is(s);
    is.imbue( std::locale::classic() );
    for (int i = 0; i < k; ++i) {
        if ( !(is >> v[i]) || !std::isfinite(v[i]) ) {
            return false;
        }
    }
    std::string rest;

    return !(is >> rest);
}

// The lines of text, trimmed, without blank lines (as the .csp readers see them).
std::vector<std::string>
cspLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::size_t b = 0;
    while ( b < text.size() ) {
        std::size_t e = text.find('\n', b);
        if (e == std::string::npos) {
            e = text.size();
        }
        std::string line = trim( text.substr(b, e - b) );
        if ( !line.empty() ) {
            lines.push_back( std::move(line) );
        }
        b = e + 1;
    }

    return lines;
}

// The plug-in's keys of a METADATA block.
struct Metadata
{
    bool format1 = false;
    int size[3] = {0, 0, 0};
    int prelut = -1; // 0 linear, 1 log
    double lo[3], hi[3];
    bool hasLo = false, hasHi = false;
    bool hasThreshold = false;
    std::uint32_t threshold = 0;
    bool weightsOrder = false, weightsEncoding = false;
    long long count = -1;
    bool hasCrc = false;
    std::uint32_t crc = 0;
    std::string base64;
    bool weightsClosed = false;
};

void
parseMetadataLine(const std::string& line,
                  bool* inWeights,
                  Metadata* m)
{
    if (*inWeights) {
        if (line == "MatchGrade.weights.end") {
            *inWeights = false;
            m->weightsClosed = true;
        } else {
            m->base64 += line;
        }

        return;
    }
    if (line == "MatchGrade.weights.begin") {
        *inWeights = true;
        m->base64.clear();
        m->weightsClosed = false;

        return;
    }
    if ( !startsWith(line, kKeyPrefix) ) {
        return; // the title, or free text
    }
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos) {
        return;
    }
    const std::string key = trim( line.substr(std::strlen(kKeyPrefix), colon - std::strlen(kKeyPrefix) ) );
    const std::string value = trim( line.substr(colon + 1) );
    double v[3];
    if (key == "format") {
        m->format1 = (value == "1");
    } else if (key == "lut.size") {
        if ( parseNumbers(value, 3, v) ) {
            for (int c = 0; c < 3; ++c) {
                m->size[c] = (v[c] == std::floor(v[c]) && v[c] >= 0. && v[c] <= 1e6) ? static_cast<int>(v[c]) : 0;
            }
        }
    } else if (key == "lut.prelut") {
        m->prelut = (value == "linear") ? 0 : (value == "log") ? 1 : -1;
    } else if (key == "domain.min") {
        m->hasLo = parseNumbers(value, 3, m->lo);
    } else if (key == "domain.max") {
        m->hasHi = parseNumbers(value, 3, m->hi);
    } else if (key == "threshold") {
        m->hasThreshold = parseNumbers(value, 1, v) && (v[0] >= 0.) && (v[0] <= 4294967295.) && ( v[0] == std::floor(v[0]) );
        m->threshold = m->hasThreshold ? static_cast<std::uint32_t>(v[0]) : 0;
    } else if (key == "weights.order") {
        m->weightsOrder = (value == "r-fastest");
    } else if (key == "weights.encoding") {
        m->weightsEncoding = (value == "base64-f32le");
    } else if (key == "weights.count") {
        // at most the nodes of the largest cube, before the conversion
        m->count = ( parseNumbers(value, 1, v) && (v[0] >= 0.) && (v[0] <= 128. * 128. * 128.) && ( v[0] == std::floor(v[0]) ) ) ?
                   static_cast<long long>(v[0]) : -1;
    } else if (key == "weights.crc32") {
        m->hasCrc = (value.size() == 8) && (value.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos);
        m->crc = m->hasCrc ? static_cast<std::uint32_t>( std::stoul(value, nullptr, 16) ) : 0;
    }
}

// The weights of the block, if their count and CRC-32 match (section 11).
bool
decodeWeights(const Metadata& m,
              std::size_t nodes,
              std::vector<float>* w)
{
    if ( !m.weightsOrder || !m.weightsEncoding || !m.weightsClosed || !m.hasCrc ||
         (m.count < 0) || (static_cast<std::size_t>(m.count) != nodes) ) {
        return false;
    }
    std::vector<unsigned char> bytes;
    if ( !base64Decode(m.base64, &bytes) || (bytes.size() != 4 * nodes) ||
         ( crc32( bytes.data(), bytes.size() ) != m.crc ) ) {
        return false;
    }
    w->resize(nodes);
    for (std::size_t i = 0; i < nodes; ++i) {
        const float f = getF32(&bytes[4 * i]);
        if ( !std::isfinite(f) || (f < 0.f) ) {
            return false;
        }
        (*w)[i] = f;
    }

    return true;
}

// The cube coordinate in [0, 1] of x through a pre-LUT of points (in, out), joined linearly.
double
preLutAt(const std::vector<double>& in,
         const std::vector<double>& out,
         double x)
{
    if (x <= in.front() ) {
        return out.front();
    }
    if (x >= in.back() ) {
        return out.back();
    }
    const std::size_t k = static_cast<std::size_t>( std::upper_bound(in.begin(), in.end(), x) - in.begin() ) - 1;
    const double f = (x - in[k]) / (in[k + 1] - in[k]);

    return out[k] + f * (out[k + 1] - out[k]);
}

// The trilinear interpolation of a cube of n^3 nodes (red fastest) at u in node units.
void
cubeAt(const std::vector<double>& cube,
       int n,
       const double u[3],
       double y[3])
{
    int i[3];
    double f[3];
    for (int c = 0; c < 3; ++c) {
        const double uc = std::min(std::max(u[c], 0.), n - 1.);
        i[c] = std::min(static_cast<int>( std::floor(uc) ), n - 2);
        f[c] = uc - i[c];
    }
    y[0] = y[1] = y[2] = 0.;
    for (int db = 0; db < 2; ++db) {
        for (int dg = 0; dg < 2; ++dg) {
            for (int dr = 0; dr < 2; ++dr) {
                const double w = (dr ? f[0] : 1. - f[0]) * (dg ? f[1] : 1. - f[1]) * (db ? f[2] : 1. - f[2]);
                const std::size_t node = (i[0] + dr) + static_cast<std::size_t>(n) * ( (i[1] + dg) + static_cast<std::size_t>(n) * (i[2] + db) );
                for (int c = 0; c < 3; ++c) {
                    y[c] += w * cube[3 * node + c];
                }
            }
        }
    }
}

bool
fail(CspImport* out,
     const char* why)
{
    out->error = why;

    return false;
}

std::string
xmlEscape(const std::string& s)
{
    std::string r;
    for (char c : s) {
        switch (c) {
        case '&': r += "&amp;"; break;
        case '<': r += "&lt;"; break;
        case '>': r += "&gt;"; break;
        case '"': r += "&quot;"; break;
        case '\'': r += "&apos;"; break;
        default: r += c;
        }
    }

    return r;
}
} // namespace

std::string
cspTitle(const std::string& s)
{
    std::string t;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        t += (u < 0x20 || u == 0x7F) ? ' ' : (u > 0x7E) ? '?' : c;
    }
    t = trim(t);
    if ( t.empty() ) {
        t = "MatchGrade";
    }
    const std::string up = upper(t);
    // a title that the reader would take for a block delimiter or for one of the plug-in's keys
    if ( startsWith(up, "BEGIN METADATA") || startsWith(up, "END METADATA") || startsWith(t, "MatchGrade.") ) {
        t = "MatchGrade " + t;
    }

    return t;
}

std::string
writeCsp(const Analysis& a,
         const std::string& title)
{
    NumberStream os;
    os << "CSPLUTV100\n3D\n\nBEGIN METADATA\n";
    os << cspTitle(title) << '\n';
    os << "MatchGrade.format: 1\n";
    os << "MatchGrade.lut.size: " << a.n << ' ' << a.n << ' ' << a.n << '\n';
    os << "MatchGrade.lut.prelut: " << (a.log ? "log" : "linear") << '\n';
    os << "MatchGrade.domain.min: ";
    writeTriple(os, a.lo, 17);
    os << "\nMatchGrade.domain.max: ";
    writeTriple(os, a.hi, 17);
    os << "\nMatchGrade.threshold: " << a.threshold << '\n';
    const std::vector<unsigned char> bytes = weightBytes(a.weights);
    char crc[16];
    std::snprintf( crc, sizeof crc, "%08x", static_cast<unsigned>( crc32( bytes.data(), bytes.size() ) ) );
    os << "MatchGrade.weights.order: r-fastest\n";
    os << "MatchGrade.weights.encoding: base64-f32le\n";
    os << "MatchGrade.weights.count: " << a.weights.size() << '\n';
    os << "MatchGrade.weights.crc32: " << crc << '\n';
    os << "MatchGrade.weights.begin\n";
    const std::string b64 = base64Encode( bytes.data(), bytes.size() );
    for (std::size_t i = 0; i < b64.size(); i += kBase64Columns) {
        os << b64.substr(i, kBase64Columns) << '\n';
    }
    os << "MatchGrade.weights.end\nEND METADATA\n\n";

    // the pre-LUT of each channel: two points, or linear within each cell of the log positions
    for (int c = 0; c < 3; ++c) {
        if (!a.log) {
            os << "2\n" << a.lo[c] << ' ' << a.hi[c] << "\n0 1\n";
            continue;
        }
        const int points = kCspPointsPerCell * (a.n - 1) + 1;
        std::vector<double> in, out;
        in.reserve(points);
        out.reserve(points);
        for (int i = 0; i < a.n - 1; ++i) {
            const double p0 = position(a, c, i);
            const double p1 = position(a, c, i + 1);
            for (int s = 0; s < kCspPointsPerCell; ++s) {
                const double f = static_cast<double>(s) / kCspPointsPerCell;
                in.push_back(p0 + f * (p1 - p0) );
                out.push_back( (i + f) / (a.n - 1) );
            }
        }
        in.push_back( position(a, c, a.n - 1) );
        out.push_back(1.);
        os << points << '\n';
        for (int k = 0; k < points; ++k) {
            os << (k ? " " : "") << in[k];
        }
        os << '\n';
        for (int k = 0; k < points; ++k) {
            os << (k ? " " : "") << out[k];
        }
        os << '\n';
    }

    // the cube, red fastest, in linear values
    os << '\n' << a.n << ' ' << a.n << ' ' << a.n << '\n';
    const std::size_t nodes = a.nodeCount();
    for (std::size_t i = 0; i < nodes; ++i) {
        os << linearValue(a, 3 * i) << ' ' << linearValue(a, 3 * i + 1) << ' ' << linearValue(a, 3 * i + 2) << '\n';
    }

    return os.str();
} // writeCsp

std::string
writeCube(const Analysis& a,
          const std::string& title,
          bool* resampled)
{
    *resampled = a.log;
    NumberStream os;
    std::string t = cspTitle(title);
    std::replace(t.begin(), t.end(), '"', '\'');
    os << "TITLE \"" << t << "\"\n";
    os << "LUT_3D_SIZE " << a.n << '\n';
    double lo[3], hi[3];
    for (int c = 0; c < 3; ++c) {
        lo[c] = position(a, c, 0);
        hi[c] = position(a, c, a.n - 1);
    }
    os << "DOMAIN_MIN ";
    writeTriple(os, lo, 9);
    os << "\nDOMAIN_MAX ";
    writeTriple(os, hi, 9);
    os << '\n';
    if (!a.log) {
        const std::size_t nodes = a.nodeCount();
        for (std::size_t i = 0; i < nodes; ++i) {
            os << a.values[3 * i] << ' ' << a.values[3 * i + 1] << ' ' << a.values[3 * i + 2] << '\n';
        }

        return os.str();
    }
    // the log grade, through its application (section 4.2), on a grid evenly spaced in linear values
    const Lut lut(a);
    for (int k = 0; k < a.n; ++k) {
        for (int j = 0; j < a.n; ++j) {
            for (int i = 0; i < a.n; ++i) {
                const int idx[3] = {i, j, k};
                double x[3], y[3];
                for (int c = 0; c < 3; ++c) {
                    const double t01 = (idx[c] == a.n - 1) ? 1. : static_cast<double>(idx[c]) / (a.n - 1);
                    x[c] = lo[c] + t01 * (hi[c] - lo[c]);
                }
                lut.apply(x, y);
                os << y[0] << ' ' << y[1] << ' ' << y[2] << '\n';
            }
        }
    }

    return os.str();
} // writeCube

std::string
writeCdl(const CDL& cdl,
         const std::string& id,
         CdlFile kind)
{
    NumberStream os;
    os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    std::string indent;
    if (kind == CdlFile::eCCC) {
        os << "<ColorCorrectionCollection xmlns=\"urn:ASC:CDL:v1.01\">\n";
        indent = "    ";
    } else if (kind == CdlFile::eCDL) {
        os << "<ColorDecisionList xmlns=\"urn:ASC:CDL:v1.01\">\n    <ColorDecision>\n";
        indent = "        ";
    }
    os << indent << "<ColorCorrection id=\"" << xmlEscape(id) << "\">\n";
    os << indent << "    <SOPNode>\n";
    os << indent << "        <Slope>";
    writeTriple(os, cdl.slope, 9);
    os << "</Slope>\n" << indent << "        <Offset>";
    writeTriple(os, cdl.offset, 9);
    os << "</Offset>\n" << indent << "        <Power>";
    writeTriple(os, cdl.power, 9);
    os << "</Power>\n" << indent << "    </SOPNode>\n";
    os << indent << "    <SatNode>\n";
    os << indent << "        <Saturation>" << cdl.saturation << "</Saturation>\n";
    os << indent << "    </SatNode>\n";
    os << indent << "</ColorCorrection>\n";
    if (kind == CdlFile::eCCC) {
        os << "</ColorCorrectionCollection>\n";
    } else if (kind == CdlFile::eCDL) {
        os << "    </ColorDecision>\n</ColorDecisionList>\n";
    }

    return os.str();
} // writeCdl

bool
readCsp(const std::string& text,
        CspImport* out)
{
    *out = CspImport();
    const std::vector<std::string> lines = cspLines(text);
    if ( lines.empty() || (lines[0] != "CSPLUTV100") ) {
        return fail(out, "it is not a .csp file (no CSPLUTV100 line)");
    }
    if ( (lines.size() < 2) || (upper(lines[1]) != "3D") ) {
        return fail(out, "it is not a 3D LUT");
    }
    std::size_t l = 2;
    Metadata m;
    if ( (l < lines.size() ) && startsWith(upper(lines[l]), "BEGIN METADATA") ) {
        bool inWeights = false;
        for (++l; l < lines.size() && !startsWith(upper(lines[l]), "END METADATA"); ++l) {
            parseMetadataLine(lines[l], &inWeights, &m);
        }
        if ( l == lines.size() ) {
            return fail(out, "its METADATA block has no END METADATA line");
        }
        ++l;
    }

    // the rest is numbers: three pre-LUTs (a count, its inputs, its outputs), the cube size and the cube
    std::string body;
    for (; l < lines.size(); ++l) {
        body += lines[l];
        body += '\n';
    }
    std::istringstream is(body);
    is.imbue( std::locale::classic() );
    std::vector<double> in[3], outv[3];
    for (int c = 0; c < 3; ++c) {
        double count;
        if ( !(is >> count) || (count < 2.) || ( count != std::floor(count) ) ) {
            return fail(out, "a pre-LUT has fewer than two points");
        }
        // each point takes at least two characters of the text, so that a bad count allocates
        // nothing large before the values are read
        if ( count > static_cast<double>( body.size() ) / 2. ) {
            return fail(out, "a pre-LUT is incomplete");
        }
        in[c].resize( static_cast<std::size_t>(count) );
        outv[c].resize( static_cast<std::size_t>(count) );
        for (double& v : in[c]) {
            if ( !(is >> v) || !std::isfinite(v) ) {
                return fail(out, "a pre-LUT is incomplete");
            }
        }
        for (double& v : outv[c]) {
            if ( !(is >> v) || !std::isfinite(v) ) {
                return fail(out, "a pre-LUT is incomplete");
            }
        }
        for (std::size_t k = 1; k < in[c].size(); ++k) {
            if ( !(in[c][k] > in[c][k - 1]) || (outv[c][k] < outv[c][k - 1]) ) {
                return fail(out, "a pre-LUT is not increasing");
            }
        }
        if ( !(outv[c].back() > outv[c].front() ) ) {
            return fail(out, "a pre-LUT is constant");
        }
    }
    double size[3];
    for (double& s : size) {
        if ( !(is >> s) ) {
            return fail(out, "the cube size is missing");
        }
    }
    if ( (size[0] != size[1]) || (size[0] != size[2]) || ( size[0] != std::floor(size[0]) ) ||
         (size[0] < kLutResMin) || (size[0] > kLutResMax) ) {
        return fail(out, "its cube is not n x n x n with n from 2 to 128");
    }
    const int n = static_cast<int>(size[0]);
    const std::size_t nodes = static_cast<std::size_t>(n) * n * n;
    std::vector<double> cube(3 * nodes);
    for (double& v : cube) {
        // the node values are stored as floats: a finite double beyond FLT_MAX would become
        // infinite
        if ( !(is >> v) || !( std::fabs(v) <= FLT_MAX ) ) {
            return fail(out, "its cube is incomplete or holds a non-finite value");
        }
    }
    std::string rest;
    if (is >> rest) {
        return fail(out, "it holds more values than its cube");
    }

    Analysis& a = out->analysis;
    a.n = n;
    a.values.resize(3 * nodes);
    // The plug-in's own file: the domain, the pre-LUT and the threshold of its METADATA block
    out->fromPlugin = m.format1 && (m.size[0] == n) && (m.size[1] == n) && (m.size[2] == n) && (m.prelut >= 0) &&
                      m.hasLo && m.hasHi && m.hasThreshold;
    if (out->fromPlugin) {
        for (int c = 0; c < 3; ++c) {
            if ( !(m.hi[c] > m.lo[c]) ) {
                out->fromPlugin = false;
            }
        }
    }
    if (out->fromPlugin) {
        a.log = (m.prelut == 1);
        for (int c = 0; c < 3; ++c) {
            a.lo[c] = m.lo[c];
            a.hi[c] = m.hi[c];
        }
        for (std::size_t i = 0; i < 3 * nodes; ++i) {
            a.values[i] = static_cast<float>( a.log ? cineonCode(cube[i]) : cube[i] );
        }
        out->withWeights = decodeWeights(m, nodes, &a.weights);
        a.threshold = out->withWeights ? m.threshold : 0;
        if (!out->withWeights) {
            a.weights.assign(nodes, 1.f);
        }

        return true;
    }

    // A file of another tool: a fixed grade, every node weight 1 and the threshold 0
    a.log = false;
    a.threshold = 0;
    a.weights.assign(nodes, 1.f);
    const bool twoPoints = (in[0].size() == 2) && (in[1].size() == 2) && (in[2].size() == 2);
    if (twoPoints) {
        // the domain is where the pre-LUT reaches 0 and 1
        for (int c = 0; c < 3; ++c) {
            const double slope = (in[c][1] - in[c][0]) / (outv[c][1] - outv[c][0]);
            a.lo[c] = in[c][0] + (0. - outv[c][0]) * slope;
            a.hi[c] = in[c][0] + (1. - outv[c][0]) * slope;
            if ( !std::isfinite(a.lo[c]) || !std::isfinite(a.hi[c]) || !(a.hi[c] > a.lo[c]) ) {
                return fail(out, "its pre-LUT gives an empty domain");
            }
        }
        for (std::size_t i = 0; i < 3 * nodes; ++i) {
            a.values[i] = static_cast<float>(cube[i]);
        }

        return true;
    }
    // resampled onto an evenly spaced grid over the pre-LUT's inputs, its points joined linearly
    out->resampled = true;
    for (int c = 0; c < 3; ++c) {
        a.lo[c] = in[c].front();
        a.hi[c] = in[c].back();
    }
    for (int k = 0; k < n; ++k) {
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const int idx[3] = {i, j, k};
                double u[3], y[3];
                for (int c = 0; c < 3; ++c) {
                    const double t01 = (idx[c] == n - 1) ? 1. : static_cast<double>(idx[c]) / (n - 1);
                    const double x = a.lo[c] + t01 * (a.hi[c] - a.lo[c]);
                    u[c] = preLutAt(in[c], outv[c], x) * (n - 1);
                }
                cubeAt(cube, n, u, y);
                const std::size_t node = i + static_cast<std::size_t>(n) * (j + static_cast<std::size_t>(n) * k);
                for (int c = 0; c < 3; ++c) {
                    a.values[3 * node + c] = static_cast<float>(y[c]);
                }
            }
        }
    }

    return true;
} // readCsp
} // namespace MatchGrade
