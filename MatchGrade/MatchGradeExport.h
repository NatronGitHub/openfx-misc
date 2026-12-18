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
 * MatchGrade's files (MatchGrade.md, section 11): the 3D LUT as a .csp, with the stored analysis in
 * its METADATA block, or as a .cube; the CDL as ASC CDL XML (.cc, .ccc or .cdl); and the .csp
 * import. Plain text, without an OpenColorIO dependency; the functions read and write strings,
 * and the plug-in opens the files.
 */

#ifndef openfx_misc_MatchGradeExport_h
#define openfx_misc_MatchGradeExport_h

#include <string>

#include "MatchGradeAnalysis.h"
#include "MatchGradeCore.h"

namespace MatchGrade {

// The text of a .csp of a (not empty): the title is the METADATA block's first line (made
// printable ASCII, see cspTitle).
std::string writeCsp(const Analysis& a, const std::string& title);

// The text of a .cube of a (not empty). A log grade is resampled onto an evenly spaced grid in
// linear values over its domain, and *resampled is then set to true.
std::string writeCube(const Analysis& a, const std::string& title, bool* resampled);

// The three nestings of the ASC CDL XML that the readers of OpenColorIO 2.6.0 accept.
enum class CdlFile
{
    eCC,  // a <ColorCorrection>
    eCCC, // in a <ColorCorrectionCollection>
    eCDL, // in a <ColorDecision> inside a <ColorDecisionList>
};
std::string writeCdl(const CDL& cdl, const std::string& id, CdlFile kind);

// What readCsp found.
struct CspImport
{
    Analysis analysis;        // the grade, without a Pitié transport
    bool withWeights = false; // a .csp of the plug-in, with valid weights: the analysis is restored
    bool fromPlugin = false;  // the METADATA block holds the plug-in's keys (format 1)
    bool resampled = false;   // a pre-LUT of more than two points was resampled onto the grid
    std::string error;        // why the file was refused, empty on success
};
// Reads the text of a .csp (with \n or \r\n line ends). On failure, returns false with
// out->error set. A file of another tool, without weights, loads as a fixed grade: every node
// weight 1 and the trust threshold 0, as the Pitié bake (section 12.5).
bool readCsp(const std::string& text, CspImport* out);

// s made a single line of printable ASCII: other bytes become '?', control characters and newlines
// spaces; leading and trailing spaces are removed, and a line that would start with BEGIN METADATA
// or END METADATA (in any case) gets a prefix.
std::string cspTitle(const std::string& s);

} // namespace MatchGrade

#endif // openfx_misc_MatchGradeExport_h
