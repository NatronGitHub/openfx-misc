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
 * OFX Shadertoy plugin.
 */

#include "Shadertoy.h"

#include <string>
#include <cstring>
#include <cctype> // isalnum
#include <cstdio>
#include <cassert>
#include <algorithm>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <set>

using namespace std;

namespace Shadertoy {

/*
   static inline
   bool
   isspace(char c)
   {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t';
   }
 */

static inline
bool
isspacenonewline(char c)
{
    return c == ' ' || c == '\t';
}

void
getChannelInfo(const char* fragmentShader,
               unsigned channel,
               std::string& label,
               std::string& hint,
               ShadertoyPlugin::FilterEnum& filter,
               ShadertoyPlugin::WrapEnum& wrap)
{
    // the first comment "// iChannelX:" or "//iChannelX:"
    assert(channel < 10);
    const std::string iChannelX = std::string("iChannel") + (char)('0' + channel) + ':';
    const char* tok = iChannelX.c_str();
    const char* tokpos = strstr(fragmentShader, tok);
    while (tokpos != NULL) {
        const char* before = tokpos;
        while ( before > fragmentShader && isspacenonewline(before[-1]) ) {
            --before;
        }
        if ( (before - fragmentShader >= 2) && (before[-1] == '/') && (before[-2] == '/') ) {
            break;
        }
        tokpos = strstr(tokpos + 1, tok);
    }
    if (tokpos == NULL) {
        label.clear();
        hint.clear();

        return;
    }

    //printf("found label!\n");
    const char* sstart = tokpos + strlen(tok);
    // remove spaces from start
    while ( isspacenonewline(*sstart) ) {
        ++sstart;
    }
    // find a '(', a ',' or a newline, which marks the end of the label
    const char* send = sstart;
    while (*send && *send != '(' && *send != ',' && *send != ';' && *send != '\n' && *send != '\r') {
        ++send;
    }
    const char* hintstart = NULL;
    if (*send == '(') {
        hintstart = send + 1;
    }
    const char* valstart = NULL;
    if ( (*send == ',') || (*send == ';') ) {
        valstart = send + 1;
    }

    // remove spaces from end
    if (send > sstart) {
        --send;
    }
    while ( send >= sstart && isspacenonewline(*send) ) {
        --send;
    }
    ++send;
    if (send > sstart) {
        label = std::string(sstart, send);
    } else {
        label.clear();
    }
    if ( (hintstart == NULL) || !*hintstart ) {
        hint.clear();
    } else {
        //printf("found hint!\n");
        sstart = hintstart;
        // remove spaces from start
        while ( *sstart && isspacenonewline(*sstart) ) {
            ++sstart;
        }
        send = sstart;
        while (*send && *send != ')' && *send != '\n' && *send != '\r') {
            ++send;
        }
        // we tolerate either space or comma after closing paren
        if ( (*send == ')') && ( (send[1] == ',') || (send[1] == ';') || (send[1] == ' ') ) ) {
            valstart = send + 2;
        }
        if (*send == ')') {
            --send;
        }

        // remove spaces from end
        while ( send >= sstart && isspacenonewline(*send) ) {
            --send;
        }
        ++send;
        if (send > sstart) {
            hint = std::string(sstart, send);
        } else {
            hint.clear();
        }
    }
    while (valstart != NULL) {
        //printf("found values!\n");
        sstart = valstart;
        valstart = NULL;
        // remove spaces from start
        while ( *sstart && isspacenonewline(*sstart) ) {
            ++sstart;
        }
        bool isFilter = (std::strncmp(sstart, "filter", 6) == 0);
        bool isWrap = (std::strncmp(sstart, "wrap", 4) == 0);

        if (isFilter || isWrap) {
            if (isFilter) {
                sstart += 6;
            } else if (isWrap) {
                sstart += 4;
            }

            while ( *sstart && isspacenonewline(*sstart) ) {
                ++sstart;
            }
            if (*sstart == '=') {
                // parse value
                ++sstart;
                std::vector<double> values;
                while ( *sstart && isspacenonewline(*sstart) ) {
                    ++sstart;
                }
                if (isFilter) {
                    if (std::strncmp(sstart, "nearest", 7) == 0) { // strlen("nearest") == 7
                        filter = ShadertoyPlugin::eFilterNearest;
                        sstart += 7;
                    } else if (std::strncmp(sstart, "linear", 6) == 0) {
                        filter = ShadertoyPlugin::eFilterLinear;
                        sstart += 6;
                    } else if (std::strncmp(sstart, "mipmap", 6) == 0) {
                        filter = ShadertoyPlugin::eFilterMipmap;
                        sstart += 6;
                    } else if (std::strncmp(sstart, "anisotropic", 11) == 0) {
                        filter = ShadertoyPlugin::eFilterAnisotropic;
                        sstart += 11;
                    }
                } else if (isWrap) {
                    if (std::strncmp(sstart, "repeat", 6) == 0) {
                        wrap = ShadertoyPlugin::eWrapRepeat;
                        sstart += 6;
                    } else if (std::strncmp(sstart, "clamp", 5) == 0) {
                        wrap = ShadertoyPlugin::eWrapClamp;
                        sstart += 5;
                    } else if (std::strncmp(sstart, "mirror", 6) == 0) {
                        wrap = ShadertoyPlugin::eWrapMirror;
                        sstart += 6;
                    }
                }
                // look for ','
                while ( *sstart && isspacenonewline(*sstart) ) {
                    ++sstart;
                }
                if ( ( (*sstart == ',') || (*sstart == ';') ) && sstart[1] ) {
                    //printf("found next value\n");
                    valstart = sstart + 1;
                }
            }
        }
    }
} // getChannelInfo

// the value of the first of the comments in tags found in the source (the text that follows it), or NULL
static const char*
findComment(const char* fragmentShader,
            std::initializer_list<const char*> tags)
{
    for (const char* tag : tags) {
        const char* found = strstr(fragmentShader, tag);
        if (found != NULL) {
            found += strlen(tag);
            while ( isspacenonewline(*found) ) {
                ++found;
            }

            return found;
        }
    }

    return NULL;
}

void
getBboxInfo(const char* fragmentShader,
            ShadertoyPlugin::BBoxEnum& bbox)
{
    const char* sstart = findComment(fragmentShader, {"// BBox:", "// Bbox:", "// bbox:"});
    if (sstart == NULL) {
        return;
    }

    if ( (std::strncmp(sstart, "Default", 7) == 0) || (std::strncmp(sstart, "default", 7) == 0) ) {
        bbox = ShadertoyPlugin::eBBoxDefault;
    }
    if ( ( std::strncmp(sstart, "Union", 5) == 0) || ( std::strncmp(sstart, "union", 5) == 0) ) {
        bbox = ShadertoyPlugin::eBBoxUnion;
    } else if ( (std::strncmp(sstart, "Intersection", 12) == 0) || (std::strncmp(sstart, "intersection", 12) == 0) ) {
        bbox = ShadertoyPlugin::eBBoxIntersection;
    } else if ( (std::strncmp(sstart, "iChannel", 8) == 0) || (std::strncmp(sstart, "ichannel", 8) == 0) ) {
        // get the channel number;
        int num = atoi(sstart + 8);
        if ( (0 <= num) && (num < SHADERTOY_NBINPUTS) ) { // valid channels are 0..SHADERTOY_NBINPUTS-1
            bbox = (ShadertoyPlugin::BBoxEnum)(ShadertoyPlugin::eBBoxIChannel + num);
        }
    }
}

bool
getLanguageInfo(const char* fragmentShader,
                ShadertoyPlugin::ShaderLanguageEnum& language)
{
    const char* value = findComment(fragmentShader, {"// Language:", "// language:", "//Language:", "//language:"});
    if (value == NULL) {
        return false;
    }
    // "WebGL 2", "WebGL2" or "webgl2", and any text after it
    for (const char* name = "webgl"; *name; ++name, ++value) {
        if (std::tolower( (unsigned char)*value ) != *name) {
            return false; // another language (e.g. GLSL): not ours
        }
    }
    while ( isspacenonewline(*value) ) {
        ++value;
    }
    if ( ( (*value != '1') && (*value != '2') ) || std::isdigit( (unsigned char)value[1] ) ) {
        return false;
    }
    language = (*value == '2') ? ShadertoyPlugin::eShaderLanguageWebGL2 : ShadertoyPlugin::eShaderLanguageWebGL1;

    return true;
}

// The identifiers of a GLSL text, without those of its comments.
static std::set<std::string>
identifiers(const std::string& text)
{
    std::set<std::string> ids;
    std::size_t i = 0;
    while ( i < text.size() ) {
        const unsigned char c = (unsigned char)text[i];
        if (text.compare(i, 2, "//") == 0) {
            i = text.find('\n', i);
        } else if (text.compare(i, 2, "/*") == 0) {
            i = text.find("*/", i + 2);
            if (i != std::string::npos) {
                i += 2;
            }
        } else if ( std::isalnum(c) || (c == '_') ) { // (also a number: 1u or 2.0f are not identifiers)
            std::size_t end = i;
            while ( end < text.size() && ( std::isalnum( (unsigned char)text[end] ) || (text[end] == '_') ) ) {
                ++end;
            }
            ids.insert( text.substr(i, end - i) );
            i = end;
        } else {
            ++i;
        }
    }

    return ids;
}

const char*
tabName(int tab)
{
    static const char* const names[SHADERTOY_NBTABS + 1] = {"Buffer A", "Buffer B", "Buffer C", "Buffer D", "Image", "Common"};

    assert(0 <= tab && tab <= eTabCommon);

    return names[tab];
}

bool
isBlank(const std::string& source)
{
    return source.find_first_not_of(" \t\r\n") == std::string::npos;
}

// without the white space and the case: "Buffer A", "buffer a" and "BufferA" are the same name
static std::string
simplifiedName(const std::string& name)
{
    std::string simplified;
    for (char c : name) {
        if ( !std::isspace( (unsigned char)c ) ) {
            simplified += (char)std::tolower( (unsigned char)c );
        }
    }

    return simplified;
}

// the tab of this name, or -1
static int
tabOfName(const std::string& name)
{
    const std::string simplified = simplifiedName(name);
    for (int tab = 0; tab <= eTabCommon; ++tab) {
        if ( simplified == simplifiedName( tabName(tab) ) ) {
            return tab;
        }
    }

    return -1;
}

bool
splitTabs(const std::string& file,
          ShaderSources& sources,
          bool& hasTabs,
          std::string& error)
{
    sources.fill( std::string() );
    hasTabs = false;
    std::string header; // the text before the first tab
    std::string unknown; // the first name that is not one of a tab
    std::string* current = &header;
    std::size_t start = 0;
    while ( start < file.size() ) {
        std::size_t end = file.find('\n', start);
        end = (end == std::string::npos) ? file.size() : end + 1;
        const std::string line = file.substr(start, end - start);
        start = end;
        const std::string simplified = simplifiedName(line);
        if (simplified.compare(0, 6, "//tab:") != 0) {
            *current += line;
            continue;
        }
        const int tab = tabOfName( simplified.substr(6) );
        if (tab < 0) {
            // an ordinary comment, if the file has no tabs
            if ( unknown.empty() ) {
                unknown = line.substr(line.find(':') + 1);
                unknown.erase( 0, unknown.find_first_not_of(" \t") );
                unknown.erase(unknown.find_last_not_of(" \t\r\n") + 1);
            }
            *current += line;
            continue;
        }
        hasTabs = true;
        current = &sources[tab];
    }
    if ( hasTabs && !unknown.empty() ) {
        error = "the tab \"" + unknown + "\" is not supported: the tabs are Common, Buffer A to Buffer D, and Image";

        return false;
    }
    if (!hasTabs) {
        sources[eTabImage] = header;
    } else if ( !isBlank(header) ) {
        sources[eTabCommon] = header + sources[eTabCommon];
    }

    return true;
} // splitTabs

ShadertoyPlugin::TabChannel
getTabChannel(const ShaderSources& sources,
              int tab,
              unsigned channel,
              const ShadertoyPlugin::TabChannel* previous)
{
    // (the comment of the tab is the first one found)
    const std::string text = sources[tab] + '\n' + sources[eTabCommon];
    ShadertoyPlugin::TabChannel c;
    getChannelInfo(text.c_str(), channel, c.label, c.hint, c.filter, c.wrap);
    c.input = previous ? previous->input : (int)channel;
    const int inputTab = tabOfName(c.label);
    if ( (0 <= inputTab) && (inputTab < SHADERTOY_NBBUFFERS) ) {
        const int buffer = SHADERTOY_NBINPUTS + inputTab;
        if ( !isBlank(sources[inputTab]) ) {
            c.input = buffer;
            c.label.clear();
        } else if (c.input == buffer) { // the label of the input of the node, which may be the image of another Shadertoy
            c.input = (int)channel;
        }
    }
    const std::string simplified = simplifiedName(c.label);
    for (int i = 0; i < SHADERTOY_NBINPUTS; ++i) {
        if ( simplified == std::string("ichannel") + (char)('0' + i) ) {
            c.input = i;
            c.label.clear();
        }
    }
    if ( previous && (c.input != previous->input) ) {
        previous = nullptr; // its filter and its wrap mode were set for another image
    }
    // the filter and the wrap mode again, now that their defaults are known: those of the web site for a buffer
    const bool likeBuffer = (tab != eTabImage) || (c.input >= SHADERTOY_NBINPUTS);
    c.filter = previous ? previous->filter : likeBuffer ? ShadertoyPlugin::eFilterLinear : ShadertoyPlugin::eFilterMipmap;
    c.wrap = previous ? previous->wrap : likeBuffer ? ShadertoyPlugin::eWrapClamp : ShadertoyPlugin::eWrapRepeat;
    std::string label;
    getChannelInfo(text.c_str(), channel, label, c.hint, c.filter, c.wrap);

    return c;
}

bool
usesChannel(const ShaderSources& sources,
            int tab,
            unsigned channel)
{
    const std::string name = std::string("iChannel") + (char)('0' + channel);
    for (int t : {tab, (int)eTabCommon}) {
        const std::set<std::string> ids = identifiers(sources[t]);
        if ( ids.count(name) || ids.count("iChannel") ) { // (iChannel##n, in a macro, may be any channel)
            return true;
        }
    }

    return false;
}

TabGraph
getTabGraph(const int (&reads)[SHADERTOY_NBTABS][SHADERTOY_NBINPUTS])
{
    TabGraph graph;
    std::vector<int> tabs(1, eTabImage); // used, and not visited yet

    graph.used[eTabImage] = true;
    while ( !tabs.empty() ) {
        const int tab = tabs.back();
        tabs.pop_back();
        for (int input : reads[tab]) {
            const int buffer = input - SHADERTOY_NBINPUTS;
            if (buffer < 0) {
                continue;
            }
            if (buffer >= tab) {
                graph.readsPrevious[buffer] = graph.hasFeedback = true;
            } else {
                graph.lastReader[buffer] = (std::max)(graph.lastReader[buffer], tab);
            }
            if (!graph.used[buffer]) {
                graph.used[buffer] = true;
                tabs.push_back(buffer);
            }
        }
    }

    return graph;
}

std::string
nameLogTabs(const std::string& log,
            int tab)
{
    // The lines are "ERROR: 0:12: message" (macOS, AMD, Intel), "0(12) : message" (NVIDIA) or "0:12(5): message" (Mesa),
    // where 0 is the tab and 1 is Common, see imageShaderSource()
    std::string named;
    std::size_t start = 0;
    while ( start < log.size() ) {
        std::size_t end = log.find('\n', start);
        end = (end == std::string::npos) ? log.size() : end + 1;
        const std::string line = log.substr(start, end - start);
        start = end;
        const std::size_t digit = line.find_first_of("0123456789");
        const bool atStart = (digit == 0) || ( (digit != std::string::npos) && (digit >= 2) && (line.compare(digit - 2, 2, ": ") == 0) );
        if ( atStart && ( (line[digit] == '0') || (line[digit] == '1') ) &&
             ( digit + 2 < line.size() ) && ( (line[digit + 1] == ':') || (line[digit + 1] == '(') ) &&
             std::isdigit( (unsigned char)line[digit + 2] ) ) {
            std::size_t rest = digit + 2;
            while ( rest < line.size() && std::isdigit( (unsigned char)line[rest] ) ) {
                ++rest;
            }
            named += line.substr(0, digit) + tabName(line[digit] == '0' ? tab : (int)eTabCommon) + ", line " + line.substr(digit + 2, rest - digit - 2);
            if ( (rest < line.size()) && (line[rest] == ')') ) {
                ++rest;
            }
            named += line.substr(rest);
        } else {
            named += line;
        }
    }

    return named;
} // nameLogTabs

std::string
getTabsHint(const std::string& source)
{
    ShaderSources sources;
    bool hasTabs;
    std::string error;
    splitTabs(source, sources, hasTabs, error);

    return hasTabs ? std::string("lines \"// Tab:\" separate the tabs of a file only: save the source and use \"Load from File\", or "
                                 "copy each tab into its own source") : std::string();
}

std::string
getLanguageHint(const std::string& source,
                const std::string& log,
                ShadertoyPlugin::ShaderLanguageEnum language)
{
    // what only the other language has
    static const char* const webGL2Only[] = {
        "texelFetch", "texelFetchOffset", "textureLod", "textureLodOffset", "textureGrad", "textureGradOffset",
        "textureOffset", "textureProj", "textureProjLod", "textureProjGrad", "textureSize", "uint", "uvec2", "uvec3", "uvec4",
        "floatBitsToInt", "floatBitsToUint", "intBitsToFloat", "uintBitsToFloat", "packHalf2x16", "unpackHalf2x16",
        "packUnorm2x16", "unpackUnorm2x16", "packSnorm2x16", "unpackSnorm2x16", "switch", "iFrameRate", "HW_PERFORMANCE"
    };
    // only if the compiler complains about them: shaders written for WebGL 1 often define these themselves
    static const char* const webGL2Functions[] = {
        "round", "roundEven", "trunc", "modf", "isnan", "isinf", "inverse", "determinant", "sinh", "cosh", "tanh",
        "asinh", "acosh", "atanh"
    };
    // only if the compiler complains about them: Mesa accepts texture2D in WebGL 2
    static const char* const webGL1Only[] = {
        "texture2D", "texture2DLod", "texture2DLodEXT", "texture2DGradEXT", "texture2DProj", "textureCube", "iGlobalTime",
        "gl_FragColor", "gl_FragData", "varying", "attribute"
    };
    const std::set<std::string> inSource = identifiers(source);
    const std::set<std::string> inLog = identifiers(log);
    const bool isWebGL2 = (language == ShadertoyPlugin::eShaderLanguageWebGL2);
    std::string found;
    const auto search = [&](const char* const* begin, const char* const* end, bool needsLog) {
                            for (const char* const* it = begin; it != end; ++it) {
                                const bool logged = inLog.count(*it) > 0;
                                // the first one that the compiler names, else the first one of the source
                                if ( inSource.count(*it) && ( logged || (!needsLog && found.empty() ) ) ) {
                                    found = *it;
                                    if (logged) {
                                        return true;
                                    }
                                }
                            }

                            return false;
                        };
    if (isWebGL2) {
        search(std::begin(webGL1Only), std::end(webGL1Only), true);
    } else if ( !search(std::begin(webGL2Only), std::end(webGL2Only), false) ) {
        search(std::begin(webGL2Functions), std::end(webGL2Functions), true);
    }
    if ( found.empty() ) {
        return std::string();
    }

    return found + " needs Shader Language " + (isWebGL2 ? "WebGL 1" : "WebGL 2");
} // getLanguageHint

void
getExtraParameterInfo(const char* fragmentShader,
                      ShadertoyPlugin::ExtraParameter &p)
{
    std::string startstr = std::string("uniform ") + ShadertoyPlugin::mapUniformTypeToStr( p.getType() ) + ' ' + p.getName();
    const char* tok = startstr.c_str();
    const size_t toklen = startstr.size();
    const char* tokpos = strstr(fragmentShader, tok);
    // skip matches where the name is only a prefix of a longer identifier (e.g. "amp" in "amplitude")
    while ( tokpos && ( std::isalnum( (unsigned char)tokpos[toklen] ) || (tokpos[toklen] == '_') ) ) {
        tokpos = strstr(tokpos + 1, tok);
    }
    if (tokpos == NULL) {
        return;
    }

    //printf("found uniform!\n");
    p.setPos(int(tokpos - fragmentShader));
    const char* sstart = tokpos + strlen(tok);
    // look for ';' before EOF
    while (*sstart && *sstart != '\n' && *sstart != '\r' && *sstart != ';') {
        ++sstart;
    }
    if ( !*sstart || (*sstart == '\n') ) {
        //printf("did not find ';'!\n");
        return;
    }
    // skip spaces
    ++sstart;
    while ( *sstart && isspacenonewline(*sstart) ) {
        ++sstart;
    }
    // are we at a comment? if not, then there is nothing here
    if ( !sstart[0] || (sstart[0] != '/') || !sstart[1] || (sstart[1] != '/') ) {
        //printf("did not find comment!\n");
        return;
    }
    // skip the slashes
    ++sstart;
    ++sstart;
    // skip the spaces
    while ( *sstart && isspacenonewline(*sstart) ) {
        ++sstart;
    }
    // find a '(', a ',' or a newline, which marks the end of the label
    const char* send = sstart;
    while (*send && *send != '(' && *send != ',' && *send != ';' && *send != '\n' && *send != '\r') {
        ++send;
    }
    const char* hintstart = NULL;
    if (*send == '(') {
        hintstart = send + 1;
    }
    const char* valstart = NULL;
    if ( (*send == ',') || (*send == ';') ) {
        valstart = send + 1;
    }

    // remove spaces from end
    if (send > sstart) {
        --send;
    }
    while ( send >= sstart && isspacenonewline(*send) ) {
        --send;
    }
    ++send;
    if (send > sstart) {
        p.setLabel( std::string(sstart, send) );
    }
    if (hintstart != NULL) {
        //printf("found hint!\n");
        sstart = hintstart;
        // remove spaces from start
        while ( *sstart && isspacenonewline(*sstart) ) {
            ++sstart;
        }
        int depth = 0; // handle paren nesting
        send = sstart;
        while (*send && (depth > 0 || *send != ')') && *send != '\n' && *send != '\r') {
            if (*send == '(') {
                ++depth;
            } else if (*send == ')' && depth > 0) {
                --depth;
            }
            ++send;
        }
        // we tolerate either space or comma after closing paren
        if ( (*send == ')') && ( (send[1] == ',') || (send[1] == ';') || (send[1] == ' ') ) ) {
            valstart = send + 2;
        }
        if (*send == ')') {
            --send;
        }

        // remove spaces from end
        while ( send >= sstart && isspacenonewline(*send) ) {
            --send;
        }
        ++send;
        if (send > sstart) {
            p.setHint( std::string(sstart, send) );
        }
    }
    while (valstart != NULL) {
        //printf("found values!\n");
        sstart = valstart;
        valstart = NULL;
        // remove spaces from start
        while ( *sstart && isspacenonewline(*sstart) ) {
            ++sstart;
        }
        bool isMin = (*sstart == 'm' && sstart[1] == 'i' && sstart[2] == 'n');
        bool isMax = (*sstart == 'm' && sstart[1] == 'a' && sstart[2] == 'x');
        if (isMin || isMax) {
            sstart += 3;
            while ( *sstart && isspacenonewline(*sstart) ) {
                ++sstart;
            }
            if (*sstart == '=') {
                // parse value
                ++sstart;
                std::vector<double> values;
                while ( *sstart && isspacenonewline(*sstart) ) {
                    ++sstart;
                }
                bool paren = false;
                if (*sstart == '(') {
                    ++sstart;
                    paren = true;
                    while ( *sstart && isspacenonewline(*sstart) ) {
                        ++sstart;
                    }
                }
                valstart = sstart;
                //printf("*sstart1=%c\n", *sstart);
                while (valstart && *valstart) {
                    // we are at the start of a value. look for the next comma or paren
                    sstart = valstart;
                    //printf("*sstart2=%c\n", *sstart);
                    send = sstart;
                    while (*send && *send != ',' && *send != ';' && (!paren || *send != ')') && *send != '\n' && *send != '\r') {
                        ++send;
                    }
                    if ( paren && ( (*send == ',') || (*send == ';') ) ) {
                        // next value;
                        //printf("found next value\n");
                        valstart = send + 1;
                    } else {
                        if ( paren && (*send == ')') ) {
                            ++send;
                        }
                        // no more values
                        valstart = NULL;
                    }
                    std::string a(sstart, send);
                    double v = std::atof( a.c_str() );
                    //printf("value=%g\n", v);
                    values.push_back(v);
                }
                //printf("setting\n");
                ShadertoyPlugin::ExtraParameter::ExtraParameterValue& v = isMax ? p.getMax() : p.getMin();
                switch ( p.getType() ) {
                case ShadertoyPlugin::eUniformTypeNone:
                    assert(false);
                    break;
                case ShadertoyPlugin::eUniformTypeBool:
                    assert(false);
                    break;
                case ShadertoyPlugin::eUniformTypeInt:
                    if (values.size() == 1) {
                        p.set(v, (int)values[0]);
                    }
                    break;
                case ShadertoyPlugin::eUniformTypeFloat:
                    if (values.size() == 1) {
                        p.set(v, (float)values[0]);
                    }
                    break;
                case ShadertoyPlugin::eUniformTypeVec2:
                    if (values.size() == 2) {
                        p.set(v, (float)values[0], (float)values[1]);
                    }
                    break;
                case ShadertoyPlugin::eUniformTypeVec3:
                    if (values.size() == 3) {
                        p.set(v, (float)values[0], (float)values[1], (float)values[2]);
                    }
                    break;
                case ShadertoyPlugin::eUniformTypeVec4:
                    if (values.size() == 4) {
                        p.set(v, (float)values[0], (float)values[1], (float)values[2], (float)values[3]);
                    }
                    break;
                }
                // look for ','
                sstart = send;
                while ( *sstart && isspacenonewline(*sstart) ) {
                    ++sstart;
                }
                if ( ( (*sstart == ',') || (*sstart == ';') ) && sstart[1] ) {
                    //printf("found next value\n");
                    valstart = sstart + 1;
                }
            }
        }
    }
} // getExtraParameterInfo

#ifdef MAIN

/*
   clang++ -g -fsanitize=address -I../openfx/Support/include -I../openfx/include -I../SupportExt -DOFX_SUPPORTS_OPENGLRENDER -DMAIN ShadertoyParse.cpp -o ShadertoyParse
 */


const char* s1 =
    "// A shader better than any other\n"
    "// iChannel0: ChannelLabel (Channel hint.)\n"
    "// iChannel1: Source (the source.); wrap=mirror, filter=linear\n"
    "// BBox: iChannel3\n"
    "uniform vec2 blurSize = vec2(5., 5.); // Blur Size (The blur size in pixels.), min=(0.1,1.2), max=(1000.,1000.)\n"
    "uniform float value = 2.; // ValueLabel (Value hint.) max=10, min=-10\n";


int
main(int argc,
     char **argv)
{
    std::string label;
    std::string hint;
    ShadertoyPlugin::WrapEnum wrap = ShadertoyPlugin::eWrapRepeat;
    ShadertoyPlugin::FilterEnum filter = ShadertoyPlugin::eFilterNearest;

    std::cout << "Shader:\n" << s1;
    for (unsigned i = 0; i < SHADERTOY_NBINPUTS; ++i) {
        getChannelInfo(s1, i, label, hint, filter, wrap);
        std::cout << "channel " << i << ":\n";
        std::cout << "label: '" << label << "'\n";
        std::cout << "hint: '" << hint << "'\n";
        std::cout << "filter: '" << (int)filter << "'\n";
        std::cout << "wrap: '" << (int)wrap << "'\n";
    }
    ShadertoyPlugin::BBoxEnum bbox;
    getBboxInfo(s1, bbox);
    std::cout << "bbox: " << (int)bbox << std::endl;
    ShadertoyPlugin::ExtraParameter p;
    p.init(ShadertoyPlugin::eUniformTypeVec2, "blurSize");
    getExtraParameterInfo(s1, p);
    std::cout << "uniform " << p.getName() << ": type='" << ShadertoyPlugin::mapUniformTypeToStr( p.getType() ) << " label='" << p.getLabel() << "', hint='" << p.getHint() << "', min=(" << p.getMin().f[0] << ',' << p.getMin().f[1] << "), max=(" << p.getMax().f[0] << ',' << p.getMax().f[1] << ")\n";
    p.init(ShadertoyPlugin::eUniformTypeFloat, "value");
    getExtraParameterInfo(s1, p);
    std::cout << "uniform " << p.getName() << ": type='" << ShadertoyPlugin::mapUniformTypeToStr( p.getType() ) << " label='" << p.getLabel() << "', hint='" << p.getHint() << "', min=" << p.getMin().f[0] << ", max=" << p.getMax().f[0] << "\n";
}

#endif

} // namespace Shadertoy
