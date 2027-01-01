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

#include <cstring> // strstr, strchr, strlen
#include <cstdio> // sscanf, vsnprintf, fwrite
#include <cassert>
#include <cmath>
#include <algorithm>
#include <memory>
#include <optional>
//#define DEBUG_TIME
#ifdef DEBUG_TIME
#include <sys/time.h>
#endif
#if defined(_MSC_VER) || defined(__STDC_LIB_EXT1__)
#include <stdio.h> // sscanf_s
#endif

#include "ofxsMacros.h"
#include "ofxsThreadSuite.h"
#include "ofxsMultiThread.h"
#include "ofxsCoords.h"

// first, check that the file is used in a good way
#if !defined(USE_OPENGL) && !defined(USE_OSMESA)
#error "USE_OPENGL or USE_OSMESA must be defined before including this file."
#endif
#if defined(USE_OPENGL) && defined(USE_OSMESA)
#error "include this file first only once, either with USE_OPENGL, or with USE_OSMESA"
#endif

#if defined(USE_OSMESA) || !( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
#define GL_GLEXT_PROTOTYPES
#endif

#ifdef USE_OSMESA
#  include <GL/gl_mangle.h>
// no GL/glu_mangle.h: Shadertoy doesn't use GLU, and an OSMesa may have no GLU (e.g. the
// one of .github/tools/build-osmesa.sh, osmesa-install's BUILD_GLU=0)
#  include <GL/osmesa.h>
#  define RENDERFUNC renderMesa
#  define contextAttached contextAttachedMesa
#  define contextDetached contextDetachedMesa
#  define ShadertoyShader ShadertoyShaderMesa // in case OpenGL and Mesa use different type definitions
#else
#  define RENDERFUNC renderGL
#  define ShadertoyShader ShadertoyShaderOpenGL
#endif

#if !defined(USE_OSMESA) && defined(__APPLE__)
#  ifndef GL_SILENCE_DEPRECATION
#  define GL_SILENCE_DEPRECATION // Yes, we are still doing OpenGL 2.1
#  endif
#  include <OpenGL/gl.h>
#  include <OpenGL/glext.h>
//#  include <OpenGL/glu.h>
#else
#  include <GL/gl.h>
#  include <GL/glext.h>
//#  include <GL/glu.h>
#endif

#if defined(USE_OPENGL) && defined(__APPLE__)
#  include "ofxsOGLCoreContext.h"
// OpenGL 3.0, which gl.h does not declare (and gl3.h can't be included with it)
extern "C" {
extern void glBindVertexArray(GLuint array);
extern void glDeleteVertexArrays(GLsizei n, const GLuint *arrays);
extern void glGenVertexArrays(GLsizei n, GLuint *arrays);
extern const GLubyte *glGetStringi(GLenum name, GLuint index);
}
#  ifndef GL_NUM_EXTENSIONS
#  define GL_NUM_EXTENSIONS 0x821D
#  endif
#  ifndef GL_TEXTURE_SWIZZLE_RGBA
#  define GL_TEXTURE_SWIZZLE_RGBA 0x8E46
#  endif
#endif
#ifndef GL_VERTEX_ARRAY_BINDING
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#endif

#include "ofxsOGLDebug.h"

#ifdef DEBUG
#include <cstdarg> // ...
#include <iostream>
#include <stdio.h> // for snprintf & _snprintf
#if defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#  include <windows.h>
#  if defined(_MSC_VER) && _MSC_VER < 1900
#    define snprintf _snprintf
#  endif
#endif // defined(_WIN32) || defined(__WIN32__) || defined(WIN32)
#endif

namespace Shadertoy {

#ifndef DEBUG
#define DPRINT(args) (void)0
#else

#define DPRINT(args) print_dbg args
static
void
print_dbg(const char *format,
          ...)
{
    char str[1024];
    va_list ap;

    va_start(ap, format);
    size_t size = sizeof(str);
#if defined(_MSC_VER)
#  if _MSC_VER >= 1400
    vsnprintf_s(str, size, _TRUNCATE, format, ap);
#  else
    if (size == 0) {      /* not even room for a \0? */
        return -1;        /* not what C99 says to do, but what windows does */
    }
    str[size - 1] = '\0';
    _vsnprintf(str, size - 1, format, ap);
#  endif
#else
    vsnprintf(str, size, format, ap);
#endif
    std::fwrite(str, sizeof(char), std::strlen(str), stderr);
    std::fflush(stderr);
#ifdef _WIN32
    OutputDebugString(str);
#endif
    va_end(ap);
}

#endif // ifndef DEBUG

#if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
static
PROC getProcAddress(LPCSTR lpszProc) {
    return wglGetProcAddress(lpszProc);
}

static
PROC getProcAddress(LPCSTR lpszProc1, LPCSTR lpszProc2) {
    PROC ret = wglGetProcAddress(lpszProc1);
    if (!ret) {
        ret = wglGetProcAddress(lpszProc2);
    }
    return ret;
}

static
PROC getProcAddress(LPCSTR lpszProc1, LPCSTR lpszProc2, LPCSTR lpszProc3) {
    PROC ret = wglGetProcAddress(lpszProc1);
    if (!ret) {
        ret = wglGetProcAddress(lpszProc2);
    }
    if (!ret) {
        ret = wglGetProcAddress(lpszProc3);
    }
    return ret;
}
#endif

#define NBINPUTS SHADERTOY_NBINPUTS
#define NBUNIFORMS SHADERTOY_NBUNIFORMS

#if defined(USE_OPENGL) && defined(__APPLE__)
// macOS has OpenGL 3.3 and above only in core-profile contexts, and the context of the host is an OpenGL 2.1 one
// (which has the fixed-function pipeline): WebGL 2 shaders are rendered in a context of ours. The images of an OpenGL
// render of the host go from one context to the other in GPU memory, see ofxsOGLCoreContext.h.
#define SHADERTOY_CORE_CONTEXT
#endif // USE_OPENGL && __APPLE__

struct ShadertoyShader
{
    ShadertoyShader()
        : language(ShadertoyPlugin::eShaderLanguageWebGL1)
        , program(0)
        , iResolutionLoc(-1)
        , iTimeLoc(-1)
        , iTimeDeltaLoc(-1)
        , iFrameRateLoc(-1)
        , iFrameLoc(-1)
        , iChannelTimeLoc(-1)
        , iMouseLoc(-1)
        , iDateLoc(-1)
        , iSampleRateLoc(-1)
        , iChannelResolutionLoc(-1)
        , ifFragCoordOffsetUniformLoc(-1)
        , iRenderScaleLoc(-1)
        , iChannelOffsetLoc(-1)
    {
        std::fill(iChannelLoc, iChannelLoc + NBINPUTS, -1);
        std::fill(iParamLoc, iParamLoc + NBUNIFORMS, -1);
    }

#ifdef SHADERTOY_CORE_CONTEXT
    std::unique_ptr<OFX::OGLCoreContext> coreContext; // where WebGL 2 shaders are compiled and rendered, created by the first one
    // the images of an OpenGL render of the host, kept for the next one: each uses as much GPU memory as an RGBA image
    std::optional<OFX::OGLSharedImage> srcShared[NBINPUTS];
    std::optional<OFX::OGLSharedImage> dstShared;
    bool sharedImagesFailed = false; // the persistent message says so

    // Give back the GPU memory of WebGL 2, once its program is deleted.
    void releaseCoreContext()
    {
        for (auto& image : srcShared) {
            image.reset();
        }
        dstShared.reset();
        coreContext.reset();
    }
#endif
    ShadertoyPlugin::ShaderLanguageEnum language; // the language of the last compilation
    std::string error; // the persistent message of the last compilation, if it failed
    GLuint program;
    GLint iResolutionLoc;
    GLint iTimeLoc;
    GLint iTimeDeltaLoc;
    GLint iFrameRateLoc;
    GLint iFrameLoc;
    GLint iChannelTimeLoc;
    GLint iMouseLoc;
    GLint iDateLoc;
    GLint iSampleRateLoc;
    GLint iChannelResolutionLoc;
    GLint ifFragCoordOffsetUniformLoc;
    GLint iRenderScaleLoc;
    GLint iChannelOffsetLoc;
    GLint iParamLoc[NBUNIFORMS];
    GLint iChannelLoc[NBINPUTS];
};

#if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
// for i in `fgrep "static PFN" ShadertoyRender.h |sed -e s@//@@ |awk '{print $2}'|fgrep -v i`; do fgrep $i /opt/osmesa/include/GL/glext.h ; done

// Program
#ifndef GL_VERSION_1_4
#define GL_MIRRORED_REPEAT                0x8370
#endif

#ifndef GL_VERSION_2_0
typedef GLuint (APIENTRYP PFNGLCREATEPROGRAMPROC)(void);
typedef void (APIENTRYP PFNGLDELETEPROGRAMPROC)(GLuint program);
typedef void (APIENTRYP PFNGLUSEPROGRAMPROC)(GLuint program);
typedef void (APIENTRYP PFNGLATTACHSHADERPROC)(GLuint program, GLuint shader);
typedef void (APIENTRYP PFNGLDETACHSHADERPROC)(GLuint program, GLuint shader);
typedef void (APIENTRYP PFNGLLINKPROGRAMPROC)(GLuint program);
typedef void (APIENTRYP PFNGLGETPROGRAMIVPROC)(GLuint program, GLenum pname, GLint *params);
typedef void (APIENTRYP PFNGLGETPROGRAMINFOLOGPROC)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
typedef void (APIENTRYP PFNGLGETSHADERINFOLOGPROC)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
typedef GLint (APIENTRYP PFNGLGETUNIFORMLOCATIONPROC)(GLuint program, const GLchar *name);
typedef void (APIENTRYP PFNGLGETUNIFORMFVPROC)(GLuint program, GLint location, GLfloat *params);
typedef void (APIENTRYP PFNGLGETUNIFORMIVPROC)(GLuint program, GLint location, GLint *params);
typedef void (APIENTRYP PFNGLGETVERTEXATTRIBDVPROC)(GLuint index, GLenum pname, GLdouble *params);
typedef void (APIENTRYP PFNGLGETVERTEXATTRIBFVPROC)(GLuint index, GLenum pname, GLfloat *params);
typedef void (APIENTRYP PFNGLGETVERTEXATTRIBIVPROC)(GLuint index, GLenum pname, GLint *params);
typedef void (APIENTRYP PFNGLGETVERTEXATTRIBPOINTERVPROC)(GLuint index, GLenum pname, void **pointer);
typedef GLboolean (APIENTRYP PFNGLISPROGRAMPROC)(GLuint program);
typedef void (APIENTRYP PFNGLUNIFORM1IPROC)(GLint location, GLint v0);
typedef void (APIENTRYP PFNGLUNIFORM2IPROC)(GLint location, GLint v0, GLint v1);
typedef void (APIENTRYP PFNGLUNIFORM3IPROC)(GLint location, GLint v0, GLint v1, GLint v2);
typedef void (APIENTRYP PFNGLUNIFORM4IPROC)(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
typedef void (APIENTRYP PFNGLUNIFORM1IVPROC)(GLint location, GLsizei count, const GLint *value);
typedef void (APIENTRYP PFNGLUNIFORM2IVPROC)(GLint location, GLsizei count, const GLint *value);
typedef void (APIENTRYP PFNGLUNIFORM3IVPROC)(GLint location, GLsizei count, const GLint *value);
typedef void (APIENTRYP PFNGLUNIFORM4IVPROC)(GLint location, GLsizei count, const GLint *value);
typedef void (APIENTRYP PFNGLUNIFORM1FPROC)(GLint location, GLfloat v0);
typedef void (APIENTRYP PFNGLUNIFORM2FPROC)(GLint location, GLfloat v0, GLfloat v1);
typedef void (APIENTRYP PFNGLUNIFORM3FPROC)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
typedef void (APIENTRYP PFNGLUNIFORM4FPROC)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
typedef void (APIENTRYP PFNGLUNIFORM1FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (APIENTRYP PFNGLUNIFORM2FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (APIENTRYP PFNGLUNIFORM3FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (APIENTRYP PFNGLUNIFORM4FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (APIENTRYP PFNGLUNIFORMMATRIX4FVPROC)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
typedef GLint (APIENTRYP PFNGLGETATTRIBLOCATIONPROC)(GLuint program, const GLchar *name);
typedef void (APIENTRYP PFNGLVERTEXATTRIB1FPROC)(GLuint index, GLfloat x);
typedef void (APIENTRYP PFNGLVERTEXATTRIB1FVPROC)(GLuint index, const GLfloat *v);
typedef void (APIENTRYP PFNGLVERTEXATTRIB2FVPROC)(GLuint index, const GLfloat *v);
typedef void (APIENTRYP PFNGLVERTEXATTRIB3FVPROC)(GLuint index, const GLfloat *v);
typedef void (APIENTRYP PFNGLVERTEXATTRIB4FVPROC)(GLuint index, const GLfloat *v);
typedef void (APIENTRYP PFNGLVERTEXATTRIBPOINTERPROC)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer);
typedef void (APIENTRYP PFNGLENABLEVERTEXATTRIBARRAYPROC)(GLuint index);
typedef void (APIENTRYP PFNGLDISABLEVERTEXATTRIBARRAYPROC)(GLuint index);
typedef void (APIENTRYP PFNGLGETACTIVEATTRIBPROC)(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name);
typedef void (APIENTRYP PFNGLBINDATTRIBLOCATIONPROC)(GLuint program, GLuint index, const GLchar *name);
typedef void (APIENTRYP PFNGLGETACTIVEUNIFORMPROC)(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name);
#endif
static PFNGLCREATEPROGRAMPROC glCreateProgram = NULL;
static PFNGLDELETEPROGRAMPROC glDeleteProgram = NULL;
static PFNGLUSEPROGRAMPROC glUseProgram = NULL;
static PFNGLATTACHSHADERPROC glAttachShader = NULL;
static PFNGLDETACHSHADERPROC glDetachShader = NULL;
static PFNGLLINKPROGRAMPROC glLinkProgram = NULL;
static PFNGLGETPROGRAMIVPROC glGetProgramiv = NULL;
static PFNGLGETPROGRAMINFOLOGPROC glGetProgramInfoLog = NULL;
static PFNGLGETSHADERINFOLOGPROC glGetShaderInfoLog = NULL;
static PFNGLGETUNIFORMLOCATIONPROC glGetUniformLocation = NULL;
static PFNGLGETUNIFORMFVPROC glGetUniformfv = NULL;
static PFNGLGETUNIFORMIVPROC glGetUniformiv = NULL;
//static PFNGLGETVERTEXATTRIBDVPROC glGetVertexAttribdv = NULL;
//static PFNGLGETVERTEXATTRIBFVPROC glGetVertexAttribfv = NULL;
//static PFNGLGETVERTEXATTRIBIVPROC glGetVertexAttribiv = NULL;
//static PFNGLGETVERTEXATTRIBPOINTERVPROC glGetVertexAttribPointerv = NULL;
//static PFNGLISPROGRAMPROC glIsProgram = NULL;
static PFNGLUNIFORM1IPROC glUniform1i = NULL;
static PFNGLUNIFORM2IPROC glUniform2i = NULL;
static PFNGLUNIFORM3IPROC glUniform3i = NULL;
static PFNGLUNIFORM4IPROC glUniform4i = NULL;
static PFNGLUNIFORM1IVPROC glUniform1iv = NULL;
static PFNGLUNIFORM2IVPROC glUniform2iv = NULL;
static PFNGLUNIFORM3IVPROC glUniform3iv = NULL;
static PFNGLUNIFORM4IVPROC glUniform4iv = NULL;
static PFNGLUNIFORM1FPROC glUniform1f = NULL;
static PFNGLUNIFORM2FPROC glUniform2f = NULL;
static PFNGLUNIFORM3FPROC glUniform3f = NULL;
static PFNGLUNIFORM4FPROC glUniform4f = NULL;
static PFNGLUNIFORM1FVPROC glUniform1fv = NULL;
static PFNGLUNIFORM2FVPROC glUniform2fv = NULL;
static PFNGLUNIFORM3FVPROC glUniform3fv = NULL;
static PFNGLUNIFORM4FVPROC glUniform4fv = NULL;
static PFNGLUNIFORMMATRIX4FVPROC glUniformMatrix4fv = NULL;
static PFNGLGETATTRIBLOCATIONPROC glGetAttribLocation = NULL;
static PFNGLVERTEXATTRIB1FPROC glVertexAttrib1f = NULL;
static PFNGLVERTEXATTRIB1FVPROC glVertexAttrib1fv = NULL;
static PFNGLVERTEXATTRIB2FVPROC glVertexAttrib2fv = NULL;
static PFNGLVERTEXATTRIB3FVPROC glVertexAttrib3fv = NULL;
static PFNGLVERTEXATTRIB4FVPROC glVertexAttrib4fv = NULL;
static PFNGLVERTEXATTRIBPOINTERPROC glVertexAttribPointer = NULL;
static PFNGLENABLEVERTEXATTRIBARRAYPROC glEnableVertexAttribArray = NULL;
static PFNGLDISABLEVERTEXATTRIBARRAYPROC glDisableVertexAttribArray = NULL;
static PFNGLGETACTIVEATTRIBPROC glGetActiveAttrib = NULL;
static PFNGLBINDATTRIBLOCATIONPROC glBindAttribLocation = NULL;
static PFNGLGETACTIVEUNIFORMPROC glGetActiveUniform = NULL;

// Shader
#ifndef GL_VERSION_2_0
typedef GLuint (APIENTRYP PFNGLCREATESHADERPROC)(GLenum type);
typedef void (APIENTRYP PFNGLDELETESHADERPROC)(GLuint shader);
typedef void (APIENTRYP PFNGLSHADERSOURCEPROC)(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length);
typedef void (APIENTRYP PFNGLCOMPILESHADERPROC)(GLuint shader);
typedef void (APIENTRYP PFNGLGETSHADERIVPROC)(GLuint shader, GLenum pname, GLint *params);
typedef GLboolean (APIENTRYP PFNGLISSHADERPROC)(GLuint shader);
#endif
static PFNGLCREATESHADERPROC glCreateShader = NULL;
static PFNGLDELETESHADERPROC glDeleteShader = NULL;
static PFNGLSHADERSOURCEPROC glShaderSource = NULL;
static PFNGLCOMPILESHADERPROC glCompileShader = NULL;
static PFNGLGETSHADERIVPROC glGetShaderiv = NULL;
//static PFNGLISSHADERPROC glIsShader = NULL;

// VBO
#ifndef GL_VERSION_1_5
typedef void (APIENTRYP PFNGLGENBUFFERSPROC)(GLsizei n, GLuint *buffers);
typedef void (APIENTRYP PFNGLBINDBUFFERPROC)(GLenum target, GLuint buffer);
typedef void (APIENTRYP PFNGLBUFFERDATAPROC)(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
#endif
static PFNGLGENBUFFERSPROC glGenBuffers = NULL;
static PFNGLBINDBUFFERPROC glBindBuffer = NULL;
static PFNGLBUFFERDATAPROC glBufferData = NULL;

//Multitexture
#ifndef GL_VERSION_1_3
typedef void (APIENTRYP PFNGLACTIVETEXTUREARBPROC)(GLenum texture);
#endif
#ifndef GL_VERSION_1_3_DEPRECATED
typedef void (APIENTRYP PFNGLCLIENTACTIVETEXTUREPROC)(GLenum texture);
typedef void (APIENTRYP PFNGLMULTITEXCOORD2FROC)(GLenum target, GLfloat s, GLfloat t);
#endif
static PFNGLACTIVETEXTUREARBPROC glActiveTexture = NULL;
//static PFNGLCLIENTACTIVETEXTUREPROC glClientActiveTexture = NULL;
//static PFNGLMULTITEXCOORD2FPROC glMultiTexCoord2f = NULL;

// Framebuffers
#ifndef GL_ARB_framebuffer_object
typedef GLboolean (APIENTRYP PFNGLISFRAMEBUFFERPROC)(GLuint framebuffer);
typedef void (APIENTRYP PFNGLBINDFRAMEBUFFERPROC)(GLenum target, GLuint framebuffer);
typedef void (APIENTRYP PFNGLDELETEFRAMEBUFFERSPROC)(GLsizei n, const GLuint *framebuffers);
typedef void (APIENTRYP PFNGLGENFRAMEBUFFERSPROC)(GLsizei n, GLuint *framebuffers);
typedef GLenum (APIENTRYP PFNGLCHECKFRAMEBUFFERSTATUSPROC)(GLenum target);
typedef void (APIENTRYP PFNGLFRAMEBUFFERTEXTURE1DPROC)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
typedef void (APIENTRYP PFNGLFRAMEBUFFERTEXTURE2DPROC)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
typedef void (APIENTRYP PFNGLFRAMEBUFFERTEXTURE3DPROC)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level, GLint zoffset);
typedef void (APIENTRYP PFNGLFRAMEBUFFERRENDERBUFFERPROC)(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer);
typedef void (APIENTRYP PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)(GLenum target, GLenum attachment, GLenum pname, GLint *params);
typedef void (APIENTRYP PFNGLGENERATEMIPMAPPROC)(GLenum target);
#endif
//static PFNGLISFRAMEBUFFERPROC glIsFramebuffer = NULL;
static PFNGLBINDFRAMEBUFFERPROC glBindFramebuffer = NULL;
static PFNGLDELETEFRAMEBUFFERSPROC glDeleteFramebuffers = NULL;
static PFNGLGENFRAMEBUFFERSPROC glGenFramebuffers = NULL;
static PFNGLCHECKFRAMEBUFFERSTATUSPROC glCheckFramebufferStatus = NULL;
//PFNGLFRAMEBUFFERTEXTURE1DPROC glFramebufferTexture1D = NULL;
static PFNGLFRAMEBUFFERTEXTURE2DPROC glFramebufferTexture2D = NULL;
//PFNGLFRAMEBUFFERTEXTURE3DPROC glFramebufferTexture3D = NULL;
static PFNGLFRAMEBUFFERRENDERBUFFERPROC glFramebufferRenderbuffer = NULL;
//PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC glGetFramebufferAttachmentParameteriv = NULL;
static PFNGLGENERATEMIPMAPPROC glGenerateMipmap = NULL;
#ifndef GL_VERSION_2_0
typedef void (APIENTRYP PFNGLDRAWBUFFERSPROC) (GLsizei n, const GLenum *bufs);
#endif
static PFNGLDRAWBUFFERSPROC glDrawBuffers = NULL;

#ifdef USE_DEPTH
typedef void (APIENTRYP PFNGLGENRENDERBUFFERSPROC)(GLsizei n, GLuint* renderbuffers);
typedef void (APIENTRYP PFNGLBINDRENDERBUFFERPROC)(GLenum target, GLuint renderbuffer);
typedef void (APIENTRYP PFNGLRENDERBUFFERSTORAGEPROC)(GLenum target, GLenum internalformat, GLsizei width, GLsizei height);
typedef void (APIENTRYP PFNGLDELETERENDERBUFFERSPROC)(GLsizei n, const GLuint* renderbuffers);
static PFNGLGENRENDERBUFFERSPROC glGenRenderbuffers;
static PFNGLBINDRENDERBUFFERPROC glBindRenderbuffer;
static PFNGLRENDERBUFFERSTORAGEPROC glRenderbufferStorage;
static PFNGLDELETERENDERBUFFERSPROC glDeleteRenderbuffers;
#endif

// Sync Objects https://www.opengl.org/wiki/Sync_Object
#ifndef GL_ARB_sync
//typedef GLsync (APIENTRYP PFNGLFENCESYNCPROC)(GLenum condition, GLbitfield flags);
//typedef GLboolean (APIENTRYP PFNGLISSYNCPROC)(GLsync sync);
//typedef void (APIENTRYP PFNGLDELETESYNCPROC)(GLsync sync);
//typedef GLenum (APIENTRYP PFNGLCLIENTWAITSYNCPROC)(GLsync sync, GLbitfield flags, GLuint64 timeout);
//typedef void (APIENTRYP PFNGLWAITSYNCPROC)(GLsync sync, GLbitfield flags, GLuint64 timeout);
#endif
#ifndef GL_ARB_vertex_array_object
typedef void (APIENTRYP PFNGLBINDVERTEXARRAYPROC)(GLuint array);
typedef void (APIENTRYP PFNGLDELETEVERTEXARRAYSPROC)(GLsizei n, const GLuint *arrays);
typedef void (APIENTRYP PFNGLGENVERTEXARRAYSPROC)(GLsizei n, GLuint *arrays);
#endif
static PFNGLBINDVERTEXARRAYPROC glBindVertexArray = NULL;
static PFNGLDELETEVERTEXARRAYSPROC glDeleteVertexArrays = NULL;
static PFNGLGENVERTEXARRAYSPROC glGenVertexArrays = NULL;

//static PFNGLFENCESYNCPROC glFenceSync = NULL;
//static PFNGLISSYNCPROC glIsSync = NULL;
//static PFNGLDELETESYNCPROC glDeleteSync = NULL;
//static PFNGLCLIENTWAITSYNCPROC glClientWaitSync = NULL;
//static PFNGLWAITSYNCPROC glWaitSync = NULL;

#endif // if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )

// Delete the GL program of a shader. The GL context that owns the program must be current (except our own context,
// see SHADERTOY_CORE_CONTEXT): deleting the ShadertoyShader alone would leak the program on each context detach.
static
void
deleteShaderProgram(ShadertoyShader* shader)
{
    if (!shader) {
        return;
    }
#if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
    // glDeleteProgram is a function pointer, loaded in contextAttached()
    if (glDeleteProgram == NULL) {
        shader->program = 0;

        return;
    }
#endif
    if (shader->program) {
#ifdef SHADERTOY_CORE_CONTEXT
        std::optional<OFX::OGLCoreContext::Scope> coreContext;
        if (shader->language == ShadertoyPlugin::eShaderLanguageWebGL2) {
            coreContext.emplace(*shader->coreContext);
            if (!*coreContext) {
                shader->program = 0; // it will be deleted with its context

                return;
            }
        }
#endif
        glDeleteProgram(shader->program);
        shader->program = 0;
    }
}

static
int
glutExtensionSupported( const char* extension )
{
    const char *extensions, *start;
    const size_t len = std::strlen( extension );

    /* Make sure there is a current window, and thus a current context available */
    //FREEGLUT_EXIT_IF_NOT_INITIALISED ( "glutExtensionSupported" );
    //freeglut_return_val_if_fail( fgStructure.CurrentWindow != NULL, 0 );

    if ( std::strchr(extension, ' ') ) {
        return 0;
    }
    start = extensions = (const char *) glGetString(GL_EXTENSIONS);

    /* XXX consider printing a warning to stderr that there's no current
     * rendering context.
     */
    //freeglut_return_val_if_fail( extensions != NULL, 0 );
    if (extensions == NULL) {
        return 0;
    }

    while (1) {
        const char *p = std::strstr(extensions, extension);
        if (!p) {
            return 0;  /* not found */
        }
        /* check that the match isn't a super string */
        if ( ( (p == start) || (p[-1] == ' ') ) && ( (p[len] == ' ') || (p[len] == 0) ) ) {
            return 1;
        }
        /* skip the false match and continue */
        extensions = p + len;
    }

    return 0;
}

static inline
bool
starts_with(const std::string &str,
            const std::string &prefix)
{
    return (str.substr( 0, prefix.size() ) == prefix);
}

#ifdef USE_OSMESA
struct ShadertoyPlugin::OSMesaPrivate
{
    OSMesaPrivate(ShadertoyPlugin *effect)
        : _effect(effect)
        , _ctx(0)
        , _ctxFormat(0)
        , _ctxDepthBits(0)
        , _ctxStencilBits(0)
        , _ctxAccumBits(0)
        , _ctxCpuDriver(ShadertoyPlugin::eCPUDriverSoftPipe)
        , _openGLContextData()
    {
        assert(_openGLContextData.imageShader == NULL);
        _openGLContextData.imageShader = new ShadertoyShader;
    }

    ~OSMesaPrivate()
    {
        /* destroy the context */
        if (_ctx) {
            // make the context current, with a dummy buffer
            unsigned char buffer[4];
            OSMesaMakeCurrent(_ctx, buffer, GL_UNSIGNED_BYTE, 1, 1);
            _effect->contextDetachedMesa(NULL);
            // the program belongs to this context, which is about to be destroyed
            deleteShaderProgram( (ShadertoyShader*)_openGLContextData.imageShader );
            OSMesaMakeCurrent(_ctx, NULL, 0, 0, 0); // detach buffer from context
            OSMesaMakeCurrent(NULL, NULL, 0, 0, 0); // disactivate the context (not really recessary)
            OSMesaDestroyContext( _ctx );
            assert( !OSMesaGetCurrentContext() );
        }
        delete (ShadertoyShader*)_openGLContextData.imageShader;
        _openGLContextData.imageShader = NULL;
    }

    void setContext(GLenum format,
                    GLint depthBits,
                    GLenum type,
                    GLint stencilBits,
                    GLint accumBits,
                    CPUDriverEnum cpuDriver,
                    void* buffer,
                    GLsizei width,
                    GLsizei height,
                    GLsizei rowLength,
                    GLboolean yUp)
    {
        bool newContext = false;

        if (!buffer) {
            //printf("%p before OSMesaMakeCurrent(%p,buf=NULL), OSMesaGetCurrentContext=%p\n", pthread_self(), _ctx, OSMesaGetCurrentContext());
            OSMesaMakeCurrent(_ctx, NULL, 0, 0, 0);

            return;
        }
        if ( !_ctx || ( (format      != _ctxFormat) ||
                        (depthBits   != _ctxDepthBits) ||
                        (stencilBits != _ctxStencilBits) ||
                        (accumBits   != _ctxAccumBits) ||
                        (cpuDriver   != _ctxCpuDriver) ) ) {
            /* destroy the context */
            if (_ctx) {
                //printf("%p before OSMesaDestroyContext(%p), OSMesaGetCurrentContext=%p\n", pthread_self(), _ctx, OSMesaGetCurrentContext());
                // make the context current, with a dummy buffer
                unsigned char buffer[4];
                OSMesaMakeCurrent(_ctx, buffer, GL_UNSIGNED_BYTE, 1, 1);
                _effect->contextDetachedMesa(NULL);
                // the program belongs to this context, which is about to be destroyed:
                // delete it, and do not delete its stale name in the new context
                deleteShaderProgram( (ShadertoyShader*)_openGLContextData.imageShader );
                OSMesaMakeCurrent(_ctx, NULL, 0, 0, 0); // detach buffer from context
                OSMesaMakeCurrent(NULL, NULL, 0, 0, 0); // disactivate the context (not really recessary)
                OSMesaDestroyContext( _ctx );
                assert( !OSMesaGetCurrentContext() );
                _ctx = 0;
            }
            assert(!_ctx);

            /* Create an RGBA-mode context */
#if defined(OSMESA_GALLIUM_DRIVER) && (OSMESA_MAJOR_VERSION * 100 + OSMESA_MINOR_VERSION >= 1102)
            /* specify Z, stencil, accum sizes */
            {
                int attribs[100], n = 0;

                attribs[n++] = OSMESA_FORMAT;
                attribs[n++] = (int)format;
                attribs[n++] = OSMESA_DEPTH_BITS;
                attribs[n++] = depthBits;
                attribs[n++] = OSMESA_STENCIL_BITS;
                attribs[n++] = stencilBits;
                attribs[n++] = OSMESA_ACCUM_BITS;
                attribs[n++] = accumBits;
                attribs[n++] = OSMESA_GALLIUM_DRIVER;
                attribs[n++] = (int)cpuDriver;
                attribs[n++] = 0;
                _ctx = OSMesaCreateContextAttribs( attribs, NULL );
            }
#else
#if OSMESA_MAJOR_VERSION * 100 + OSMESA_MINOR_VERSION >= 305
            /* specify Z, stencil, accum sizes */
            _ctx = OSMesaCreateContextExt( format, depthBits, stencilBits, accumBits, NULL );
#else
            _ctx = OSMesaCreateContext( format, NULL );
#endif
#endif
            if (!_ctx) {
                DPRINT( ("OSMesaCreateContext failed!\n") );
                OFX::throwSuiteStatusException(kOfxStatFailed);

                return;
            }
            _ctxFormat = format;
            _ctxDepthBits = depthBits;
            _ctxStencilBits = stencilBits;
            _ctxAccumBits = accumBits;
            _ctxCpuDriver = cpuDriver;
            newContext = true;
        }
        // optional: enable Gallium postprocess filters
#if OSMESA_MAJOR_VERSION * 100 + OSMESA_MINOR_VERSION >= 1000
        //OSMesaPostprocess(_ctx, const char *filter, unsigned enable_value);
#endif

        //printf("%p before OSMesaMakeCurrent(%p), OSMesaGetCurrentContext=%p\n", pthread_self(), _ctx, OSMesaGetCurrentContext());

        /* Bind the buffer to the context and make it current */
        if ( !OSMesaMakeCurrent( _ctx, buffer, type, width, height ) ) {
            DPRINT( ("OSMesaMakeCurrent failed!\n") );
            OFX::throwSuiteStatusException(kOfxStatFailed);

            return;
        }
        OSMesaPixelStore(OSMESA_Y_UP, yUp);
        OSMesaPixelStore(OSMESA_ROW_LENGTH, rowLength);
        if (newContext) {
            _effect->contextAttachedMesa(false);
            OpenGLContextData* contextData = &_openGLContextData;
            // force recompiling the shader
            contextData->imageShaderID = 0;
            contextData->imageShaderUniformsID = 0;
            contextData->haveAniso = glutExtensionSupported("GL_EXT_texture_filter_anisotropic");
            if (contextData->haveAniso) {
                GLfloat MaxAnisoMax;
                glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &MaxAnisoMax);
                contextData->maxAnisoMax = MaxAnisoMax;
                DPRINT( ("GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT = %f\n", contextData->maxAnisoMax) );
            } else {
                contextData->maxAnisoMax = 1.;
            }
        } else {
            // set viewport
            glViewport(0, 0, width, height);
        }
    } // setContext

    OSMesaContext ctx() { return _ctx; }

    ShadertoyPlugin *_effect;
    // information about the current Mesa context
    OSMesaContext _ctx;
    GLenum _ctxFormat;
    GLint _ctxDepthBits;
    GLint _ctxStencilBits;
    GLint _ctxAccumBits;
    ShadertoyPlugin::CPUDriverEnum _ctxCpuDriver;
    OpenGLContextData _openGLContextData; // context-specific data
};

void
ShadertoyPlugin::initMesa()
{
}

void
ShadertoyPlugin::exitMesa()
{
    std::lock_guard<std::mutex> lock(_osmesaMutex);

    for (std::list<OSMesaPrivate *>::iterator it = _osmesa.begin(); it != _osmesa.end(); ++it) {
        delete *it;
    }
    _osmesa.clear();
}

#endif // USE_OSMESA


#ifdef USE_OPENGL

void
ShadertoyPlugin::initOpenGL()
{
    assert(_openGLContextData.imageShader == NULL);
    _openGLContextData.imageShader = new ShadertoyShader;
}

void
ShadertoyPlugin::exitOpenGL()
{
    delete ( (ShadertoyShader*)_openGLContextData.imageShader );
    _openGLContextData.imageShader = NULL;
}

#endif // USE_OPENGL


static
GLuint
compileShader(GLenum shaderType,
              const char *shader,
              std::string &errstr)
{
    GLuint s = glCreateShader(shaderType);

    if (s == 0) {
        DPRINT( ("Failed to create shader from\n====\n%s\n===\n", shader) );

        return 0;
    }

    glShaderSource(s, 1, &shader, NULL);
    glCompileShader(s);

    GLint param;
    glGetShaderiv(s, GL_COMPILE_STATUS, &param);
    if (param != GL_TRUE) {
        errstr = "Failed to compile ";
        errstr += (shaderType == GL_VERTEX_SHADER) ? "vertex" : "fragment";
        errstr += " shader source!\n";
        //errstr += "\n====\n";
        //errstr += shader;
        //errstr += "\n===\n";


        int infologLength = 0;
        char *infoLog;

        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &infologLength);

        if (infologLength > 0) {
            infoLog = new char[infologLength];
            glGetShaderInfoLog(s, infologLength, NULL, infoLog);
            errstr += "\nError log:\n";
            errstr += infoLog;
            delete [] infoLog;
        } else {
            errstr += "(no error log)";
        }

        glDeleteShader(s);
        DPRINT( ( "%s\n", errstr.c_str() ) );

        return 0;
    }

    return s;
} // compileShader

static
GLuint
compileAndLinkProgram(const char *vertexShader,
                      const char *fragmentShader,
                      std::string &errstr)
{
    DPRINT( ("CompileAndLink\n") );
    GLuint program = glCreateProgram();
    if (program == 0) {
        DPRINT( ("Failed to create program\n") );
        glCheckError();

        return program;
    }

    GLuint vs = compileShader(GL_VERTEX_SHADER, vertexShader, errstr);
    if (!vs) {
        glDeleteProgram(program);

        return 0;
    }
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragmentShader, errstr);
    if (!fs) {
        glDeleteShader(vs);
        glDeleteProgram(program);

        return 0;
    }

    assert(fs && vs);
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    GLint param;
    glGetProgramiv(program, GL_LINK_STATUS, &param);
    if (param != GL_TRUE) {
        errstr = "Failed to link shader program\n";
        glCheckError();
        //glGetError();
        int infologLength = 0;
        char *infoLog;

        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &infologLength);

        if (infologLength > 0) {
            infoLog = new char[infologLength];
            glGetProgramInfoLog(program, infologLength, NULL, infoLog);
            errstr += "\nError Log:\n";
            errstr += infoLog;
            delete [] infoLog;
        } else {
            errstr += "(no error log)";
        }
        //errstr += "\n==== Vertex shader source:\n";
        //errstr += vertexShader;
        //errstr += "\n==== Fragment shader source:\n";
        //errstr += fragmentShader;

        glDetachShader(program, vs);
        glDeleteShader(vs);

        glDetachShader(program, fs);
        glDeleteShader(fs);

        glDeleteProgram(program);
        DPRINT( ( "%s\n", errstr.c_str() ) );

        return 0;
    }

    assert(vs);
    glDeleteShader(vs);
    assert(fs);
    glDeleteShader(fs);

#ifdef DEBUG
    {
        GLint i;
        GLint count;
        GLint size; // size of the variable
        GLenum type; // type of the variable (float, vec3 or mat4, etc)
        // GL_FLOAT, GL_FLOAT_VEC3, GL_FLOAT_MAT4
        GLint bufSize; // maximum name length

        std::vector<GLchar> name; // variable name in GLSL
        GLsizei length; // name length

        // Attributes
        glGetProgramiv(program,  GL_ACTIVE_ATTRIBUTE_MAX_LENGTH, &bufSize);
        name.resize((unsigned)bufSize);
        count = 0;
        glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &count);
        if (count > 0) {
            DPRINT( ("Active Attributes: %d\n", count) );
        }
        for (i = 0; i < count; i++) {
            glGetActiveAttrib(program, (GLuint)i, bufSize, &length, &size, &type, &name[0]);
            glCheckError();
            DPRINT( ("Attribute #%d Type: %s Name: %s\n", i, glGetEnumString(type), (const char*)&name[0]) );
        }

        // Uniforms
        glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &bufSize);
        name.resize((unsigned)bufSize);
        count = 0;
        glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
        if (count > 0) {
            DPRINT( ("Active Uniforms: %d\n", count) );
        }
        for (i = 0; i < count; i++) {
            glGetActiveUniform(program, (GLuint)i, bufSize, &length, &size, &type, &name[0]);
            glCheckError();
            DPRINT( ("Uniform #%d Type: %s Name: %s\n", i, glGetEnumString(type), (const char*)&name[0]) );
            GLint loc = glGetUniformLocation(program, &name[0]);
            if (loc >= 0) {
                switch (type) {
                case GL_FLOAT: {
                    GLfloat v;
                    glGetUniformfv(program, loc, &v);
                    DPRINT( ("Value: %g\n", v) );
                    break;
                }
                case GL_FLOAT_VEC2: {
                    GLfloat v[2];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g)\n", v[0], v[1]) );
                    break;
                }
                case GL_FLOAT_VEC3: {
                    GLfloat v[3];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g, %g)\n", v[0], v[1], v[2]) );
                    break;
                }
                case GL_FLOAT_VEC4: {
                    GLfloat v[4];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g, %g, %g)\n", v[0], v[1], v[2], v[3]) );
                    break;
                }
                case GL_INT:
                case GL_BOOL: {
                    GLint v;
                    glGetUniformiv(program, loc, &v);
                    DPRINT( ("Value: %d\n", v) );
                    break;
                }
                case GL_INT_VEC2:
                case GL_BOOL_VEC2: {
                    GLint v[2];
                    glGetUniformiv(program, loc, v);
                    DPRINT( ("Value: (%d, %d)\n", v[0], v[1]) );
                    break;
                }
                case GL_INT_VEC3:
                case GL_BOOL_VEC3: {
                    GLint v[3];
                    glGetUniformiv(program, loc, v);
                    DPRINT( ("Value: (%d, %d, %d)\n", v[0], v[1], v[2]) );
                    break;
                }
                case GL_BOOL_VEC4:
                case GL_INT_VEC4: {
                    GLint v[4];
                    glGetUniformiv(program, loc, v);
                    DPRINT( ("Value: (%d, %d, %d, %d)\n", v[0], v[1], v[2], v[3]) );
                    break;
                }
                case GL_FLOAT_MAT2: {
                    GLfloat v[4];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g, %g, %g)\n", v[0], v[1], v[2], v[3]) );
                    break;
                }
                case GL_FLOAT_MAT3: {
                    GLfloat v[9];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g, %g, %g, %g, %g, %g, %g, %g)\n", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]) );
                    break;
                }
                case GL_FLOAT_MAT4: {
                    GLfloat v[16];
                    glGetUniformfv(program, loc, v);
                    DPRINT( ("Value: (%g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g, %g)\n", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]) );
                    break;
                }
                default:
                    break;
                } // switch
            }
        }
        glCheckError();
    }
#endif // ifdef DEBUG

    return program;
} // compileAndLinkProgram

// https://raw.githubusercontent.com/beautypi/shadertoy-iOS-v2/master/shadertoy/shaders/vertex_main.glsl
/*
   precision highp float;
   precision highp int;

   attribute vec3 position;

   void main() {
    gl_Position.xyz = position;
    gl_Position.w = 1.0;
   }

 */
static std::string vsSource = "void main() { gl_Position = ftransform(); }";
// WebGL 2: a triangle that covers the viewport, (-1,-1) (3,-1) (-1,3), without vertex data
static std::string vsSourceWebGL2 =
    "#version 330\n"
    "void main() { gl_Position = vec4(vec2((gl_VertexID & 1) * 4 - 1, (gl_VertexID & 2) * 2 - 1), 0., 1.); }\n";

// https://raw.githubusercontent.com/beautypi/shadertoy-iOS-v2/master/shadertoy/shaders/fragment_base_uniforms.glsl
/*
 #extension GL_EXT_shader_texture_lod : enable
 #extension GL_OES_standard_derivatives : enable

   precision highp float;
   precision highp int;
   precision mediump sampler2D;

   uniform vec3      iResolution;                  // viewport resolution (in pixels)
   uniform float     iTime;                        // shader playback time (in seconds)
   uniform vec4      iMouse;                       // mouse pixel coords
   uniform vec4      iDate;                        // (year, month, day, time in seconds)
   uniform float     iSampleRate;                  // sound sample rate (i.e., 44100)
   uniform vec3      iChannelResolution[4];        // channel resolution (in pixels)
   uniform float     iChannelTime[4];              // channel playback time (in sec)

   uniform vec2      ifFragCoordOffsetUniform;     // used for tiled based hq rendering
   uniform float     iTimeDelta;                   // render time (in seconds)
   uniform int       iFrame;                       // shader playback frame
 */
// improve OpenGL ES 2.0 portability,
// see https://en.wikibooks.org/wiki/OpenGL_Programming/Modern_OpenGL_Tutorial_03#OpenGL_ES_2_portability
static std::string fsHeader =
#ifdef GL_ES_VERSION_2_0
    "#version 100\n" // OpenGL ES 2.0
#else
    "#version 120\n" // OpenGL 2.1
#endif
#ifdef GL_ES_VERSION_2_0
    "#extension GL_EXT_shader_texture_lod : enable\n"
    "#extension GL_OES_standard_derivatives : enable\n"
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "precision highp int;\n"
    "#else\n"
    "precision mediump float;\n"
    "precision mediump int;\n"
    "#endif\n"
    "precision mediump sampler2D;\n"
#else
// Ignore GLES 2 precision specifiers:
    "#define lowp   \n"
    "#define mediump\n"
    "#define highp  \n"
#endif
    "uniform vec3      iResolution;\n"
    "uniform float     iGlobalTime;\n"
    "uniform float     iTime;\n"
    "uniform float     iTimeDelta;\n"
    "uniform int       iFrame;\n"
    "uniform float     iChannelTime[" STRINGISE (NBINPUTS) "];\n"
    "uniform vec3      iChannelResolution[" STRINGISE (NBINPUTS) "];\n"
    "uniform vec4      iMouse;\n"
    "uniform vec4      iDate;\n"
    "uniform float     iSampleRate;\n"
    "uniform vec2      ifFragCoordOffsetUniform;\n"
    "uniform vec2      iRenderScale;\n" // the OpenFX renderscale
    "uniform vec2      iChannelOffset[" STRINGISE (NBINPUTS) "];\n"
    "#define texture texture2D\n" // for some compatibility with newer Shadertoy>
;

// https://raw.githubusercontent.com/beautypi/shadertoy-iOS-v2/master/shadertoy/shaders/fragment_main_image.glsl
static std::string fsFooter =
    "void main(void)\n"
    "{\n"
    "  mainImage(gl_FragColor, gl_FragCoord.xy + ifFragCoordOffsetUniform );\n"
    "}\n";
// The header of a WebGL 2 shader: GLSL 3.30 is the desktop language closest to GLSL ES 3.00. As on shadertoy.com,
// main() comes before the source, so that nothing in the source can break it, and there is no iGlobalTime and no
// texture2D. The samplers follow it, then the source.
static std::string fsHeaderWebGL2 =
    "#version 330\n"
    "#ifdef GL_ARB_shading_language_packing\n" // else macOS warns, with a line number of this header
    "#extension GL_ARB_shading_language_packing : enable\n"
    "#endif\n"
    "precision highp float;\n" // these are ignored in desktop OpenGL
    "precision highp int;\n"
    "#define HW_PERFORMANCE 1\n"
    "uniform vec3      iResolution;\n"
    "uniform float     iTime;\n"
    "uniform float     iTimeDelta;\n"
    "uniform float     iFrameRate;\n"
    "uniform int       iFrame;\n"
    "uniform float     iChannelTime[" STRINGISE (NBINPUTS) "];\n"
    "uniform vec3      iChannelResolution[" STRINGISE (NBINPUTS) "];\n"
    "uniform vec4      iMouse;\n"
    "uniform vec4      iDate;\n"
    "uniform float     iSampleRate;\n"
    "uniform vec2      ifFragCoordOffsetUniform;\n"
    "uniform vec2      iRenderScale;\n" // the OpenFX renderscale
    "uniform vec2      iChannelOffset[" STRINGISE (NBINPUTS) "];\n"
    // The packing functions of GLSL ES 3.00 came to desktop OpenGL with version 4.2, or this extension, which
    // macOS does not have
    "#ifndef GL_ARB_shading_language_packing\n"
    "uint packUnorm2x16(vec2 v) { uvec2 u = uvec2(roundEven(clamp(v, 0., 1.) * 65535.)); return u.x | (u.y << 16); }\n"
    "vec2 unpackUnorm2x16(uint p) { return vec2(p & 0xffffu, p >> 16) / 65535.; }\n"
    "uint packSnorm2x16(vec2 v) { uvec2 u = uvec2(ivec2(roundEven(clamp(v, -1., 1.) * 32767.))) & 0xffffu; return u.x | (u.y << 16); }\n"
    "vec2 unpackSnorm2x16(uint p) { return clamp(vec2(ivec2(int(p << 16) >> 16, int(p) >> 16)) / 32767., -1., 1.); }\n"
    "uint ifPackHalf(float f)\n"
    "{\n"
    "  uint b = floatBitsToUint(f), s = (b >> 16) & 0x8000u, a = b & 0x7fffffffu;\n"
    "  if (a > 0x7f800000u) { return s | 0x7e00u; }\n" // NaN
    "  if (a >= 0x477ff000u) { return s | 0x7c00u; }\n" // 65520 and above round to infinity
    "  if (a < 0x38800000u) { return s | uint(roundEven(uintBitsToFloat(a) * 16777216.)); }\n" // subnormal
    "  a -= 0x38000000u;\n"
    "  return s | ((a + 0xfffu + ((a >> 13) & 1u)) >> 13);\n" // to the nearest, ties to even
    "}\n"
    "float ifUnpackHalf(uint h)\n"
    "{\n"
    "  uint s = (h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 0x3ffu;\n"
    "  if (e == 0u) { return uintBitsToFloat(s | floatBitsToUint(float(m) / 16777216.)); }\n"
    "  return uintBitsToFloat(s | ((e == 31u ? 255u : e + 112u) << 23) | (m << 13));\n"
    "}\n"
    "uint packHalf2x16(vec2 v) { return ifPackHalf(v.x) | (ifPackHalf(v.y) << 16); }\n"
    "vec2 unpackHalf2x16(uint p) { return vec2(ifUnpackHalf(p & 0xffffu), ifUnpackHalf(p >> 16)); }\n"
    "#endif\n"
    "out vec4 ifFragColor;\n"
    "void mainImage( out vec4 fragColor, in vec2 fragCoord );\n"
    "void main(void)\n"
    "{\n"
    "  vec4 color = vec4(0., 0., 0., 1.);\n"
    "  mainImage(color, gl_FragCoord.xy + ifFragCoordOffsetUniform );\n"
    "  ifFragColor = color;\n"
    "}\n"
;

// For compatibility with ShaderToy: replace the first line of str that starts with prefix (at
// the start of str or after a newline) by an empty line.
static void
removeLineStartingWith(std::string& str,
                       const char* prefix)
{
    std::size_t found = str.find(prefix);
    if ( (found != std::string::npos) && ( (found == 0) || ( (str[found - 1] == '\n') || (str[found - 1] == '\r') ) ) ) {
        std::size_t eol = str.find('\n', found);
        if (eol == std::string::npos) {
            // last line
            eol = str.size();
        }
        str.replace( found, eol - found, std::string() );
    }
}

// The fragment shader of the Image Shader source str: the header of its language, the samplers, then str (whose lines
// keep their numbers in the compiler's messages), and main() if the header does not have it.
static std::string
imageShaderSource(std::string str,
                  ShadertoyPlugin::ShaderLanguageEnum language)
{
    removeLineStartingWith(str, "const vec2 iRenderScale");
    removeLineStartingWith(str, "const vec2 iChannelOffset");
    const bool isWebGL2 = (language == ShadertoyPlugin::eShaderLanguageWebGL2);
    std::string fsSource = isWebGL2 ? fsHeaderWebGL2 : fsHeader;
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        fsSource += std::string("uniform sampler2D iChannel") + (char)('0' + i) + ";\n";
    }
    // the number of the #line directive is that of the next line since GLSL 3.30, of its own line before
    fsSource += isWebGL2 ? "#line 1\n" : "#line 0\n";
    fsSource += str + '\n';
    if (!isWebGL2) {
        fsSource += fsFooter;
    }

    return fsSource;
}

// Compile and link the fragment shader into shadertoy->program, and get the locations of the
// builtin uniforms. Returns false, with the compiler log in errstr, if it fails.
static bool
compileProgram(ShadertoyShader* shadertoy,
               const char* fragmentShader,
               std::string& errstr)
{
    const std::string& vertexShader = (shadertoy->language == ShadertoyPlugin::eShaderLanguageWebGL2) ? vsSourceWebGL2 : vsSource;
    const GLuint program = compileAndLinkProgram(vertexShader.c_str(), fragmentShader, errstr);
    shadertoy->program = program;
    if (program == 0) {
        return false;
    }
    shadertoy->iResolutionLoc        = glGetUniformLocation(program, "iResolution");
    shadertoy->iTimeLoc        = glGetUniformLocation(program, "iTime");
    if (shadertoy->iTimeLoc == -1) {
        // for backward compatibility with older (pre-0.9.3) shaders
        shadertoy->iTimeLoc        = glGetUniformLocation(program, "iGlobalTime");
    }
    shadertoy->iTimeDeltaLoc         = glGetUniformLocation(program, "iTimeDelta");
    shadertoy->iFrameRateLoc         = glGetUniformLocation(program, "iFrameRate");
    shadertoy->iFrameLoc             = glGetUniformLocation(program, "iFrame");
    shadertoy->iChannelTimeLoc       = glGetUniformLocation(program, "iChannelTime");
    shadertoy->iMouseLoc             = glGetUniformLocation(program, "iMouse");
    shadertoy->iDateLoc              = glGetUniformLocation(program, "iDate");
    shadertoy->iSampleRateLoc        = glGetUniformLocation(program, "iSampleRate");
    shadertoy->iChannelResolutionLoc = glGetUniformLocation(program, "iChannelResolution");
    shadertoy->ifFragCoordOffsetUniformLoc = glGetUniformLocation(program, "ifFragCoordOffsetUniform");
    shadertoy->iRenderScaleLoc = glGetUniformLocation(program, "iRenderScale");
    shadertoy->iChannelOffsetLoc = glGetUniformLocation(program, "iChannelOffset");
    char iChannelX[10] = "iChannelX"; // index 8 holds the channel character
    assert(NBINPUTS < 10 && iChannelX[8] == 'X');
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        iChannelX[8] = '0' + (char)i;
        shadertoy->iChannelLoc[i] = glGetUniformLocation(shadertoy->program, iChannelX);
        //printf("%s -> %d\n", iChannelX, (int)shadertoy->iChannelLoc[i]);
    }

    return true;
}

// List what the uniforms of program tell (ImageShaderParams): the inputs (iChannel*) it uses,
// whether it uses iMouse, and the extra parameters. bbox is the current BBox parameter, that the
// shader source may override.
static void
listShaderParams(GLuint program,
                 const char* fragmentShader,
                 bool isWebGL2,
                 ShadertoyPlugin::BBoxEnum bbox,
                 ShadertoyPlugin::ImageShaderParams& params)
{
    params.hasMouse = false;

    params.extraParameters.clear();
    {
        // go through the uniforms, and list extra parameters

        GLint i;
        GLint count;
        GLint size; // size of the variable
        GLenum type; // type of the variable (float, vec3 or mat4, etc)
        GLint bufSize; // maximum name length

        std::string name; // variable name in GLSL
        GLsizei length; // name length

        // Uniforms
        glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &bufSize);
        count = 0;
        glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
        if (count > 0) {
            //DPRINT( ("Active Uniforms: %d\n", count) );
        }
        params.inputEnabled.assign(NBINPUTS, false);
        for (i = 0; i < count; i++) {
            name.resize((unsigned)bufSize);
            glGetActiveUniform(program, (GLuint)i, bufSize, &length, &size, &type, &name[0]);
            glCheckError();
            name.resize((unsigned)length);
            //DPRINT( ("Uniform #%d Type: %s Name: %s\n", i, glGetEnumString(type), (const char*)&name[0]) );
            GLint loc = glGetUniformLocation(program, &name[0]);

            if (loc >= 0) {
                if ( starts_with(name, "iChannel") ) {
                    for (unsigned j = 0; j < NBINPUTS; ++j) {
                        if ( name == ( std::string("iChannel") + (char)('0' + j) ) ) {
                            params.inputEnabled[j] = true;
                            getChannelInfo(fragmentShader, j, params.inputLabel[j], params.inputHint[j], params.inputFilter[j], params.inputWrap[j]);
                            loc = -1; // go to next uniform
                            break;
                        }
                    }
                }

                // mark if shader has mouse params
                if (name == "iMouse") {
                    params.hasMouse = true;
                    continue;
                }

                if ( (name == "iResolution") ||
                     ( name == "iTime") ||
                     ( name == "iGlobalTime") ||
                     ( name == "iTimeDelta") ||
                     // (only a uniform of the header in WebGL 2: a WebGL 1 source may declare its own)
                     ( (name == "iFrameRate") && isWebGL2) ||
                     ( name == "iFrame") ||
                     ( name == "iChannelTime") ||
                     ( name == "iChannelTime[0]") ||
                     //name == "iMouse" ||
                     ( name == "iDate") ||
                     ( name == "iSampleRate") ||
                     ( name == "iChannelResolution") ||
                     ( name == "iChannelResolution[0]") ||
                     ( name == "ifFragCoordOffsetUniform") ||
                     ( name == "iRenderScale") ||
                     ( name == "iChannelOffset") ||
                     ( name == "iChannelOffset[0]") ||
                     starts_with(name, "gl_") ) {
                    // builtin uniform
                    continue;
                }
                ShadertoyPlugin::UniformTypeEnum t = ShadertoyPlugin::eUniformTypeNone;
                switch (type) {
                case GL_BOOL:
                    t = ShadertoyPlugin::eUniformTypeBool;
                    break;

                case GL_INT:
                    t = ShadertoyPlugin::eUniformTypeInt;
                    break;

                case GL_FLOAT:
                    t = ShadertoyPlugin::eUniformTypeFloat;
                    break;

                case GL_FLOAT_VEC2:
                    t = ShadertoyPlugin::eUniformTypeVec2;
                    break;

                case GL_FLOAT_VEC3:
                    t = ShadertoyPlugin::eUniformTypeVec3;
                    break;

                case GL_FLOAT_VEC4:
                    t = ShadertoyPlugin::eUniformTypeVec4;
                    break;

                default:
                    // ignore uniform
                    break;
                }
                if (t == ShadertoyPlugin::eUniformTypeNone) {
                    DPRINT( ("Uniform #%d Type: %s Name: %s NOT SUPPORTED\n", i, glGetEnumString(type), (const char*)&name[0]) );
                    continue;
                }

                ShadertoyPlugin::ExtraParameter p;
                p.init(t, name);

                switch (t) {
                case ShadertoyPlugin::eUniformTypeBool: {
                    GLint v;
                    glGetUniformiv(program, loc, &v);
                    //DPRINT( ("Value: %d\n", v) );
                    p.set(p.getDefault(), (bool)v);
                    break;
                }
                case ShadertoyPlugin::eUniformTypeInt: {
                    GLint v;
                    glGetUniformiv(program, loc, &v);
                    //DPRINT( ("Value: %d\n", v) );
                    p.set(p.getDefault(), (int)v);
                    break;
                }
                case ShadertoyPlugin::eUniformTypeFloat: {
                    GLfloat v;
                    glGetUniformfv(program, loc, &v);
                    //DPRINT( ("Value: %g\n", v) );
                    p.set(p.getDefault(), (float)v);
                    break;
                }
                case ShadertoyPlugin::eUniformTypeVec2: {
                    GLfloat v[2];
                    glGetUniformfv(program, loc, v);
                    //DPRINT( ("Value: (%g, %g)\n", v[0], v[1]) );
                    p.set(p.getDefault(), (float)v[0], (float)v[1]);
                    break;
                }
                case ShadertoyPlugin::eUniformTypeVec3: {
                    GLfloat v[3];
                    glGetUniformfv(program, loc, v);
                    //DPRINT( ("Value: (%g, %g, %g)\n", v[0], v[1], v[2]) );
                    p.set(p.getDefault(), (float)v[0], (float)v[1], (float)v[2]);
                    break;
                }
                case ShadertoyPlugin::eUniformTypeVec4: {
                    GLfloat v[4];
                    glGetUniformfv(program, loc, v);
                    //DPRINT( ("Value: (%g, %g, %g, %g)\n", v[0], v[1], v[2], v[3]) );
                    p.set(p.getDefault(), (float)v[0], (float)v[1], (float)v[2], (float)v[3]);
                    break;
                }
                default:
                    assert(false);
                    break;
                }

                // parse hint/min/max from comment
                getExtraParameterInfo(fragmentShader, p);

                params.extraParameters.push_back(p);
            } // if (loc >= 0)
            params.bbox = bbox;
            getBboxInfo(fragmentShader, params.bbox);
        } // for (i = 0; i < count; i++) {
    }

    std::sort(params.extraParameters.begin(), params.extraParameters.end(), ShadertoyPlugin::ExtraParameter::less_than_pos());
}

// The size of a sample of this type.
static std::size_t
bytesPerSample(GLenum type)
{
    return (type == GL_FLOAT) ? 4 : (type == GL_UNSIGNED_SHORT) ? 2 : 1;
}

// The sized internal format of a texture of this format (GL_RGBA or GL_ALPHA) and type.
static GLint
textureInternalFormat(GLenum format,
                      GLenum type)
{
    const bool isAlpha = (format == GL_ALPHA);
    switch (type) {
    case GL_UNSIGNED_BYTE:

        return isAlpha ? GL_ALPHA8 : GL_RGBA8;
    case GL_UNSIGNED_SHORT:

        return isAlpha ? GL_ALPHA16 : GL_RGBA16;
    default:
        assert(type == GL_FLOAT);

        return isAlpha ? GL_ALPHA32F_ARB : GL_RGBA32F_ARB;
    }
}

// Are the rows of a width-pixel wide image contiguous, from the bottom to the top, as OpenGL reads and writes them?
static bool
rowsAreContiguous(const OFX::Image& image,
                  int width)
{
    return image.getRowBytes() == width * image.getPixelBytes();
}

// Load an image, whose rows may have any stride, into level 0 of the texture that is bound to target.
static void
loadTexture(GLenum target,
            GLint internalFormat,
            GLenum format,
            GLenum type,
            const OFX::Image& image)
{
    const OfxRectI bounds = image.getBounds();
    const int width = bounds.x2 - bounds.x1;
    const int height = bounds.y2 - bounds.y1;
    const bool contiguous = rowsAreContiguous(image, width);
    glTexImage2D(target, 0, internalFormat, width, height, 0, format, type, contiguous ? image.getPixelData() : NULL);
    for (int y = 0; !contiguous && y < height; ++y) {
        glTexSubImage2D( target, 0, 0, y, width, 1, format, type, image.getPixelAddress(bounds.x1, bounds.y1 + y) );
    }
}

// Copy the contiguous RGBA pixels of the window to an image of the same depth, RGBA or Alpha (only the alpha).
static void
copyToImage(const std::vector<char>& rgba,
            const OfxRectI& window,
            OFX::Image* image)
{
    const int width = window.x2 - window.x1;
    const int dstBytes = image->getPixelBytes();
    const bool isAlpha = (image->getPixelComponents() == OFX::ePixelComponentAlpha);
    const int srcBytes = isAlpha ? (4 * dstBytes) : dstBytes;
    const char* src = rgba.data();
    for (int y = window.y1; y < window.y2; ++y) {
        char* dst = (char*)image->getPixelAddress(window.x1, y);
        if (isAlpha) {
            for (int x = 0; x < width; ++x) {
                std::memcpy(dst + (std::size_t)x * dstBytes, src + (std::size_t)x * srcBytes + 3 * dstBytes, dstBytes);
            }
        } else {
            std::memcpy(dst, src, (std::size_t)width * srcBytes);
        }
        src += (std::size_t)width * srcBytes;
    }
}

static
std::string
unsignedToString(unsigned i)
{
    if (i == 0) {
        return "0";
    }
    std::string nb;
    for (unsigned j = i; j != 0; j /= 10) {
        nb = (char)( '0' + (j % 10) ) + nb;
    }

    return nb;
}

static
void
scan_version(const char* verstr, int *major, int *minor)
{
#if defined(_MSC_VER) || defined(__STDC_LIB_EXT1__)
    if ( (verstr == NULL) || (sscanf_s(verstr, "%d.%d", major, minor) != 2) ) {
        *major = *minor = 0;
        //fprintf(stderr, "Invalid GL_VERSION format!!!\n");
    }
#else
    if ( (verstr == NULL) || (std::sscanf(verstr, "%d.%d", major, minor) != 2) ) {
        *major = *minor = 0;
        //fprintf(stderr, "Invalid GL_VERSION format!!!\n");
    }
#endif
}

static
void
getGlVersion(int *major,
             int *minor)
{
    scan_version((const char *) glGetString(GL_VERSION), major, minor);
}

// A description of the current OpenGL context, for the Renderer Info button.
static std::string
rendererInfo()
{
    const auto info = [](GLenum name) {
                          const char* value = (const char*)glGetString(name);

                          return std::string(value ? value : "N/A");
                      };
    int major, minor;
    getGlVersion(&major, &minor);
    std::string extensions = info(GL_EXTENSIONS);
#ifdef SHADERTOY_CORE_CONTEXT
    if (glGetString(GL_EXTENSIONS) == NULL) {
        // a core-profile context only lists them one by one
        glGetError();
        extensions.clear();
        GLint count = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &count);
        for (GLint i = 0; i < count; ++i) {
            const char* extension = (const char*)glGetStringi(GL_EXTENSIONS, (GLuint)i);
            if (extension) {
                extensions += extension;
                extensions += ' ';
            }
        }
    }
#endif

    return "OpenGL renderer information:"
           "\nGL_RENDERER = " + info(GL_RENDERER) +
           "\nGL_VERSION = " + info(GL_VERSION) + " (" + unsignedToString( (unsigned int)major ) + '.' + unsignedToString( (unsigned int)minor ) + ')' +
           "\nGL_VENDOR = " + info(GL_VENDOR) +
           "\nGL_SHADING_LANGUAGE_VERSION = " + info(GL_SHADING_LANGUAGE_VERSION) +
           "\nGL_EXTENSIONS = " + extensions;
}

// This file is compiled for OpenGL and for OSMesa: these classes must not be the same ones for the linker, which would
// keep one of the two.
namespace {
#ifdef USE_OPENGL
// Saves the state of the host's OpenGL context that a render may change, sets the default pixel storage and no scissor
// test, and restores the state at the end of the scope, also after an error.
class HostStateSaver
{
public:
    HostStateSaver()
        : _program(0)
        , _drawFramebuffer(0)
        , _readFramebuffer(0)
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &_program);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &_drawFramebuffer);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &_readFramebuffer);
        glPushAttrib(GL_ALL_ATTRIB_BITS);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glDisable(GL_SCISSOR_TEST); // it would clip the render, and the copy of a WebGL 2 render on macOS
        // (not pushed: the stacks may have only two levels)
        glGetFloatv(GL_PROJECTION_MATRIX, _projection);
        glGetFloatv(GL_MODELVIEW_MATRIX, _modelview);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        const GLenum zero[] = {
            GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS, GL_PACK_SWAP_BYTES,
            GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_UNPACK_SKIP_PIXELS, GL_UNPACK_SWAP_BYTES
        };
        for (GLenum name : zero) {
            glPixelStorei(name, 0);
        }
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glGetError(); // a context without one of these is not an error
    }

    ~HostStateSaver()
    {
        // the framebuffer first: the attributes include its draw buffer
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)_drawFramebuffer);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)_readFramebuffer);
        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(_projection);
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(_modelview);
        glPopClientAttrib();
        glPopAttrib(); // also the matrix mode, the viewport, the active texture unit and the texture bindings
        glUseProgram( (GLuint)_program );
        glGetError();
    }

    HostStateSaver(const HostStateSaver&) = delete;
    HostStateSaver& operator=(const HostStateSaver&) = delete;

private:
    GLint _program;
    GLint _drawFramebuffer;
    GLint _readFramebuffer;
    GLfloat _projection[16];
    GLfloat _modelview[16];
};

// Saves the parameters that a render sets on a texture of the host, and restores them at the end of the scope: they
// belong to the texture, not to the attributes of HostStateSaver.
class HostTextureSaver
{
public:
    HostTextureSaver(GLenum target,
                     GLuint index,
                     bool haveAniso)
        : _target(target)
        , _index(index)
        , _haveAniso(haveAniso)
    {
        glBindTexture(_target, _index);
        for (int i = 0; i < kCount; ++i) {
            glGetTexParameteriv(_target, names()[i], &_values[i]);
        }
        if (_haveAniso) {
            glGetTexParameterfv(_target, GL_TEXTURE_MAX_ANISOTROPY_EXT, &_aniso);
        }
        glBindTexture(_target, 0);
    }

    ~HostTextureSaver()
    {
        glBindTexture(_target, _index);
        for (int i = 0; i < kCount; ++i) {
            glTexParameteri(_target, names()[i], _values[i]);
        }
        if (_haveAniso) {
            glTexParameterf(_target, GL_TEXTURE_MAX_ANISOTROPY_EXT, _aniso);
        }
        glBindTexture(_target, 0);
        glGetError();
    }

    HostTextureSaver(const HostTextureSaver&) = delete;
    HostTextureSaver& operator=(const HostTextureSaver&) = delete;

private:
    enum { kCount = 6 };

    static const GLenum* names()
    {
        static const GLenum n[kCount] = {
            GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL
        };

        return n;
    }

    GLenum _target;
    GLuint _index;
    bool _haveAniso;
    GLint _values[kCount] = {};
    GLfloat _aniso = 1.f;
};
#endif // USE_OPENGL

// The OpenGL objects of one render, deleted at the end of the scope at the latest. The context that they were made in
// must be current then.
class RenderObjects
{
public:
    RenderObjects() = default;

    ~RenderObjects()
    {
        release();
    }

    GLuint newTexture()
    {
        GLuint texture = 0;
        glGenTextures(1, &texture);

        return add(texture);
    }

    GLuint add(GLuint texture)
    {
        _textures.push_back(texture);

        return texture;
    }

#ifdef USE_OPENGL
    GLuint newFramebuffer()
    {
        glGenFramebuffers(1, &_framebuffer);

        return _framebuffer;
    }

# ifdef USE_DEPTH
    GLuint newRenderbuffer()
    {
        glGenRenderbuffers(1, &_renderbuffer);

        return _renderbuffer;
    }

# endif
#endif

    void release()
    {
        if ( !_textures.empty() ) {
            glDeleteTextures( (GLsizei)_textures.size(), _textures.data() );
            _textures.clear();
        }
#ifdef USE_OPENGL
        if (_framebuffer) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &_framebuffer);
            _framebuffer = 0;
        }
# ifdef USE_DEPTH
        if (_renderbuffer) {
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            glDeleteRenderbuffers(1, &_renderbuffer);
            _renderbuffer = 0;
        }
# endif
#endif
    }

    RenderObjects(const RenderObjects&) = delete;
    RenderObjects& operator=(const RenderObjects&) = delete;

private:
    std::vector<GLuint> _textures;
#ifdef USE_OPENGL
    GLuint _framebuffer = 0;
# ifdef USE_DEPTH
    GLuint _renderbuffer = 0;
# endif
#endif
};
} // anonymous namespace

void
ShadertoyPlugin::RENDERFUNC(const OFX::RenderArguments &args)
{
    const double time = args.time;

#if (GL_ARB_framebuffer_object || GL_EXT_framebuffer_object) && !defined(GL_GLEXT_FUNCTION_POINTERS)
    const bool supportsMipmap = true;
#else
    const bool supportsMipmap = (bool)glGenerateMipmap;
#endif

#ifdef DEBUG_TIME
    struct timeval t1, t2;
    gettimeofday(&t1, NULL);
#endif

# ifdef OFX_SUPPORTS_OPENGLRENDER
    const OFX::ImageEffectHostDescription &gHostDescription = *OFX::getImageEffectHostDescription();
    //DPRINT( ("render: openGLSuite %s\n", gHostDescription.supportsOpenGLRender ? "found" : "not found") );
    if (gHostDescription.supportsOpenGLRender) {
        DPRINT( ("render: openGL rendering %s\n", args.openGLEnabled ? "enabled" : "DISABLED") );
    }
# endif

    const OfxRectI& renderWindow = args.renderWindow;
    //DPRINT( ("Render: window = [%d, %d - %d, %d]\n", renderWindow.x1, renderWindow.y1, renderWindow.x2, renderWindow.y2) );


    // get the output image texture
#ifdef USE_OPENGL
    OFX::auto_ptr<OFX::ImageBase> dst;
    OFX::Image *dstImage = NULL;
    OFX::Texture *dstTexture = NULL;
    if (args.openGLEnabled) {
        // (OpenGL direct rendering only)
        dstTexture = _dstClip->loadTexture(time);
        dst.reset(dstTexture);
    } else {
        // (OpenGL off-screen rendering only)
        dstImage = _dstClip->fetchImage(time);
        dst.reset(dstImage);
    }
#else
    OFX::Image *dstImage = _dstClip->fetchImage(time);
    OFX::auto_ptr<OFX::Image> dst(dstImage);
#endif
    if ( !dst.get() ) {
        OFX::throwSuiteStatusException(kOfxStatFailed);

        return;
    }
    OFX::BitDepthEnum dstBitDepth    = dst->getPixelDepth();
    OFX::PixelComponentEnum dstComponents  = dst->getPixelComponents();
    if ( ( dstBitDepth != _dstClip->getPixelDepth() ) ||
         ( dstComponents != _dstClip->getPixelComponents() ) ) {
        setPersistentMessage(OFX::Message::eMessageError, "", "OFX Host gave image with wrong depth or components");
        OFX::throwSuiteStatusException(kOfxStatFailed);

        return;
    }
# ifndef NDEBUG
    checkBadRenderScaleOrField(dst, args);
# endif
# if defined(USE_OPENGL) && defined(DEBUG)
    if (args.openGLEnabled) {
        // (OpenGL direct rendering only)
        const GLuint dstIndex = (GLuint)dstTexture->getIndex();
        const GLenum dstTarget = (GLenum)dstTexture->getTarget();
        DPRINT( ( "openGL: output texture index %d, target 0x%04X, depth %s\n",
                  dstIndex, dstTarget, mapBitDepthEnumToStr(dstBitDepth) ) );
    }
# endif

    bool inputEnable[NBINPUTS];
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        inputEnable[i] = _inputEnable[i]->getValue();
    }

    OFX::auto_ptr<const OFX::ImageBase> src[NBINPUTS];
    const OFX::Image* srcImage[NBINPUTS];
    const OFX::Texture* srcTexture[NBINPUTS];
#ifdef USE_OPENGL

    if (args.openGLEnabled) {
        // (OpenGL direct rendering only)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            srcTexture[i] = ( ( inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected() ) ?
                             _srcClips[i]->loadTexture(time) : 0 );
            src[i].reset(srcTexture[i]);
            srcImage[i] = NULL;
        }
    } else
#endif
    {
        // (OpenGL off-screen rendering or OSMesa)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            srcImage[i] = ( ( inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected() ) ?
                           _srcClips[i]->fetchImage(time) : 0 );
            src[i].reset(srcImage[i]);
            srcTexture[i] = NULL;
        }
    }

    std::vector<OFX::BitDepthEnum> srcBitDepth(NBINPUTS, OFX::eBitDepthNone);
    std::vector<OFX::PixelComponentEnum> srcComponents(NBINPUTS, OFX::ePixelComponentNone);
    std::vector<GLenum> srcTarget(NBINPUTS, GL_TEXTURE_2D);
    std::vector<GLuint> srcIndex(NBINPUTS);
    std::vector<FilterEnum> filter(NBINPUTS, eFilterNearest);
    std::vector<WrapEnum> wrap(NBINPUTS, eWrapRepeat);
    GLenum format = GL_NONE;
    GLenum type = GL_NONE;
# ifdef USE_OSMESA
# ifdef USE_DEPTH
    GLint depthBits = 24;
# else
    GLint depthBits = 0;
# endif
    GLint stencilBits = 0;
    GLint accumBits = 0;
# endif

    for (unsigned i = 0; i < NBINPUTS; ++i) {
        if ( src[i].get() ) {
            srcBitDepth[i] = src[i]->getPixelDepth();
            srcComponents[i] = src[i]->getPixelComponents();
#         ifndef NDEBUG
            if ( (srcBitDepth[i] != dstBitDepth) || (srcComponents[i] != dstComponents) ) {
                OFX::throwSuiteStatusException(kOfxStatErrImageFormat);

                return;
            }
#         endif
            // filter for each texture (nearest, linear, mipmap [default])
            // nearest = GL_NEAREST/GL_NEAREST
            // linear = GL_LINEAR/GL_LINEAR
            // mipmap = GL_LINEAR_MIPMAP_LINEAR/GL_LINEAR
            // Some shaders depend on to filter, so leave it as it is
            filter[i] = /*args.renderQualityDraft ? eFilterNearest :*/ (FilterEnum)_inputFilter[i]->getValueAtTime(time);

            // wrap for each texture (repeat [default], clamp, mirror)
            // clamp = GL_CLAMP_TO_EDGE
            wrap[i] = (WrapEnum)_inputWrap[i]->getValueAtTime(time);

# ifdef USE_OPENGL
            if (args.openGLEnabled) {
                // (OpenGL direct rendering only)
                srcIndex[i] = (GLuint)srcTexture[i]->getIndex();
                srcTarget[i] = (GLenum)srcTexture[i]->getTarget();
                DPRINT( ( "openGL: source texture %u index %d, target 0x%04X, depth %s\n",
                          i, srcIndex[i], srcTarget[i], mapBitDepthEnumToStr(srcBitDepth[i]) ) );
            }
# endif
            // XXX: check status for errors

#ifdef USE_OSMESA
            GLenum formati = GL_NONE;
            switch (srcComponents[i]) {
            case OFX::ePixelComponentRGBA:
                formati = GL_RGBA;
                break;
            case OFX::ePixelComponentAlpha:
                formati = GL_ALPHA;
                break;
            default:
                OFX::throwSuiteStatusException(kOfxStatErrImageFormat);

                return;
            }
            GLint stencilBitsi = 0;
            GLint accumBitsi = 0;
            GLenum typei = GL_NONE;
            switch (srcBitDepth[i]) {
            case OFX::eBitDepthUByte:
                typei = GL_UNSIGNED_BYTE;
                break;
            case OFX::eBitDepthUShort:
                typei = GL_UNSIGNED_SHORT;
                break;
            case OFX::eBitDepthFloat:
                typei = GL_FLOAT;
                break;
            default:
                OFX::throwSuiteStatusException(kOfxStatErrImageFormat);

                return;
            }
            if (format == GL_NONE) {
                format = formati;
                stencilBits = stencilBitsi;
                accumBits = accumBitsi;
                type = typei;
            } else {
                if ( (format != formati) ||
                     ( stencilBits != stencilBitsi) ||
                     ( accumBits != accumBitsi) ||
                     ( type != typei) ) {
                    // all inputs should have the same format
                    OFX::throwSuiteStatusException(kOfxStatErrImageFormat);
                }
            }
#endif // ifdef USE_OSMESA
        }
    }

    //const OfxRectI dstBounds = dst->getBounds();
    if (format == GL_NONE) {
        switch (dstComponents) {
        case OFX::ePixelComponentRGBA:
            format = GL_RGBA;
            break;
        case OFX::ePixelComponentAlpha:
            format = GL_ALPHA;
            break;
        default:
            OFX::throwSuiteStatusException(kOfxStatErrImageFormat);

            return;
        }
    }
    if (type == GL_NONE) {
        switch (dstBitDepth) {
        case OFX::eBitDepthUByte:
            type = GL_UNSIGNED_BYTE;
            break;
        case OFX::eBitDepthUShort:
            type = GL_UNSIGNED_SHORT;
            break;
        case OFX::eBitDepthFloat:
            type = GL_FLOAT;
            break;
        default:
            OFX::throwSuiteStatusException(kOfxStatErrImageFormat);

            return;
        }
    }
    const int w = (renderWindow.x2 - renderWindow.x1);
    const int h = (renderWindow.y2 - renderWindow.y1);
    // Without textures, the render is always RGBA, here if it can't be in the output image: OSMesa has no alpha-only
    // format, and an alpha-only framebuffer is optional in OpenGL
    std::vector<char> rgba;
    if ( dstImage && ( (dstComponents == OFX::ePixelComponentAlpha)
#ifdef USE_OPENGL
                       || !rowsAreContiguous(*dstImage, w)
#endif
                       ) ) {
        rgba.resize( (std::size_t)w * h * 4 * bytesPerSample(type) );
    }
#ifdef USE_OSMESA
    /* Allocate the image buffer */
    OSMesaPrivate *osmesa;
    {
        std::lock_guard<std::mutex> lock(_osmesaMutex);
        if ( _osmesa.empty() ) {
            osmesa = new OSMesaPrivate(this);
        } else {
            osmesa = _osmesa.back();
            _osmesa.pop_back();
        }
    }
    // Detach the buffer and make osmesa available for other renders when leaving this function,
    // even if an exception is thrown (else the OSMesaPrivate would leak).
    struct OSMesaReleaser
    {
        OSMesaReleaser(OSMesaPrivate* o,
                       std::list<OSMesaPrivate *>& l,
                       std::mutex& m)
            : osmesa(o)
            , list(l)
            , mutex(m)
        {
        }

        ~OSMesaReleaser()
        {
            release();
        }

        void release()
        {
            if (!osmesa) {
                return;
            }
            // make sure the buffer is not referenced anymore
            osmesa->setContext(0, 0, 0, 0, 0, eCPUDriverSoftPipe, NULL, 0, 0, 0, true);
            OSMesaMakeCurrent(NULL, NULL, 0, 0, 0); // disactivate the context so that it can be used from another thread
            assert(OSMesaGetCurrentContext() == NULL);

            // We're finished with this osmesa, make it available for other renders
            {
                std::lock_guard<std::mutex> lock(mutex);
                list.push_back(osmesa);
            }
            osmesa = NULL;
        }

        OSMesaPrivate* osmesa;
        std::list<OSMesaPrivate *>& list;
        std::mutex& mutex;
    };
    OSMesaReleaser osmesaReleaser(osmesa, _osmesa, _osmesaMutex);
    if (OSMesaGetCurrentContext() != NULL) {
        DPRINT( ("render error: %s\n", "Mesa context still attached") );
        glFlush(); // waits until commands are submitted but does not wait for the commands to finish executing
        glFinish(); // waits for all previously submitted commands to complete executing
        // make sure the buffer is not referenced anymore
        OSMesaMakeCurrent(NULL, NULL, 0, 0, 0); // disactivate the context so that it can be used from another thread
    }
    assert(OSMesaGetCurrentContext() == NULL); // the thread should have no Mesa context attached
    CPUDriverEnum cpuDriver = eCPUDriverSoftPipe;
    if (_cpuDriver) {
        cpuDriver = cpuDriverOfOption( _cpuDriver->getValueAtTime(time) );
    }
    // we pass the address of the first pixel, which depends on the sign of rowBytes
    GLsizei bufferRowLength = std::abs( dst->getRowBytes() ) / dst->getPixelBytes();
    GLboolean bufferYUp = (dst->getRowBytes() > 0);
    void* buffer = bufferYUp ? dstImage->getPixelAddress(renderWindow.x1, renderWindow.y1) : dstImage->getPixelAddress(renderWindow.x1, renderWindow.y2 - 1);
    if ( !rgba.empty() ) {
        buffer = rgba.data();
        bufferRowLength = w;
        bufferYUp = true;
    }
    osmesa->setContext(GL_RGBA, depthBits, type, stencilBits, accumBits, cpuDriver, buffer, w, h, bufferRowLength, bufferYUp);
#endif // ifdef USE_OSMESA

#ifdef USE_OPENGL
    OpenGLContextData* contextData = &_openGLContextData;
    if (OFX::getImageEffectHostDescription()->isNatron && !args.openGLContextData) {
        DPRINT( ("ERROR: Natron did not provide the contextData pointer to the OpenGL render func.\n") );
    }
    if (args.openGLContextData) {
        // host provided kNatronOfxImageEffectPropOpenGLContextData,
        // which was returned by kOfxActionOpenGLContextAttached
        contextData = (OpenGLContextData*)args.openGLContextData;
    } else if (!_openGLContextAttached) {
        // Sony Catalyst Edit never calls kOfxActionOpenGLContextAttached
        DPRINT( ("ERROR: OpenGL render() called without calling contextAttached() first. Calling it now.\n") );
        contextAttached(false);
        _openGLContextAttached = true;
    }
#endif
#ifdef USE_OSMESA
    OpenGLContextData* contextData = &osmesa->_openGLContextData;
#endif
    ShadertoyShader* const shadertoy = (ShadertoyShader *)contextData->imageShader;
    assert(shadertoy);
    const bool isWebGL2 = (_shaderLanguage->getValue() == eShaderLanguageWebGL2);
    const ShaderLanguageEnum language = isWebGL2 ? eShaderLanguageWebGL2 : eShaderLanguageWebGL1;

    // What the render needs from the host: read here, since its functions expect its own context, which is not the
    // current one while a WebGL 2 shader is rendered on macOS.
    unsigned int imageShaderID;
    unsigned int imageShaderUniformsID;
    bool updateParams;
    {
        std::lock_guard<std::mutex> lock(_imageShaderMutex);
        imageShaderID = _imageShaderID;
        imageShaderUniformsID = _imageShaderUniformsID;
        updateParams = _imageShaderUpdateParams;
    }
    const bool mustRecompile = (imageShaderID != contextData->imageShaderID) || (language != shadertoy->language) || updateParams;
    const bool uniformsChanged = (imageShaderUniformsID != contextData->imageShaderUniformsID);
    // (the source is read after its ID: if it changes now, the next render compiles it again)
    std::string source;
    BBoxEnum bbox = eBBoxDefault;
    if (mustRecompile) {
        _imageShaderSource->getValue(source);
        bbox = (BBoxEnum)_bbox->getValueAtTime(time);
    }
    double fps = _dstClip->getFrameRate();
    if (fps <= 0) {
        fps = 1.;
    }
    GLfloat t = (GLfloat)(time / fps);
    const OfxPointD& rs = args.renderScale;
    OfxRectI dstBoundsFull;
    OFX::Coords::toPixelEnclosing(_dstClip->getRegionOfDefinition(time), rs, _dstClip->getPixelAspectRatio(), &dstBoundsFull);
    GLfloat mouse[4];
    {
        // mouse parameters, see:
        // https://www.shadertoy.com/view/Mss3zH
        // https://www.shadertoy.com/view/4sf3RN
        // https://www.shadertoy.com/view/XsGSDz

        double x, y, xc, yc;
        if ( !_mouseParams->getValueAtTime(time) ) {
            x = y = xc = yc = 0.;
        } else {
            _mousePosition->getValueAtTime(time, x, y);
            _mouseClick->getValueAtTime(time, xc, yc);
            if ( !_mousePressed->getValueAtTime(time) ) {
                // negative is mouse released
                // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderCanvasViewController.m#L315
                xc = -xc;
                yc = -yc;
            }
        }
        mouse[0] = (GLfloat)(x * rs.x);
        mouse[1] = (GLfloat)(y * rs.y);
        mouse[2] = (GLfloat)(xc * rs.x);
        mouse[3] = (GLfloat)(yc * rs.y);
    }
    GLfloat date[4];
    {
        // https://www.shadertoy.com/view/4sf3RN
        // month starts at 0
        // day starts at 1
        // time in seconds is from 0 to 86400 (24*60*60)
        // do not use the current date, as it may generate a different image at each render
        double year, month, day, seconds;
        _date->getValueAtTime(time, year, month, day, seconds);
        year = std::floor(year);
        month = std::floor(month);
        day = std::floor(day);
        seconds += t;
        int dayincr = (int)std::floor(seconds / (24*60*60));
        seconds = seconds - dayincr * (24*60*60);
        day += dayincr;
        if (month == 0 || // jan
            month == 2 || // mar
            month == 4 || // mai
            month == 6 || // jul
            month == 7 || // aug
            month == 9 || // oct
            month == 11) { // dec
            if (day > 31) {
                day -= 31;
                month = ((int)month + 1) % 12;
            }
        } else if (month == 3 || // apr
                   month == 5 || // jun
                   month == 8 || // sep
                   month == 10) { // nov
            if (day > 30) {
                day -= 30;
                month = ((int)month + 1) % 12;
            }
        } else if (month == 1) { // feb
            if (day > 28) { // don't care about leap years
                day -= 28;
                month = ((int)month + 1) % 12;
            }
        }
        date[0] = (GLfloat)year;
        date[1] = (GLfloat)month;
        date[2] = (GLfloat)day;
        date[3] = (GLfloat)seconds;
    }
    struct ParamValue
    {
        std::string name; // (only if the uniforms must be found again)
        UniformTypeEnum type = eUniformTypeNone;
        int i = 0; // bool, int
        double f[4] = {0., 0., 0., 0.}; // float, vec2, vec3, vec4
    };
    const unsigned paramCount = (unsigned)(std::max)( 0, (std::min)(_paramCount->getValue(), (int)_paramType.size()) );
    std::vector<ParamValue> paramValues(paramCount);
    for (unsigned i = 0; i < paramCount; ++i) {
        ParamValue& p = paramValues[i];
        if (mustRecompile || uniformsChanged) {
            _paramName[i]->getValue(p.name);
        }
        p.type = (UniformTypeEnum)_paramType[i]->getValue();
        switch (p.type) {
        case eUniformTypeNone:
            break;
        case eUniformTypeBool:
            p.i = _paramValueBool[i]->getValue();
            break;
        case eUniformTypeInt:
            p.i = _paramValueInt[i]->getValue();
            break;
        case eUniformTypeFloat:
            p.f[0] = _paramValueFloat[i]->getValue();
            break;
        case eUniformTypeVec2:
            _paramValueVec2[i]->getValue(p.f[0], p.f[1]);
            break;
        case eUniformTypeVec3:
            _paramValueVec3[i]->getValue(p.f[0], p.f[1], p.f[2]);
            break;
        case eUniformTypeVec4:
            _paramValueVec4[i]->getValue(p.f[0], p.f[1], p.f[2], p.f[3]);
            break;
        }
    }

#ifdef USE_OPENGL
    HostStateSaver hostState;
#endif
    if (shadertoy->language != language) {
        // the program may belong to another context than the one of this language, see deleteShaderProgram()
        deleteShaderProgram(shadertoy);
    }
    bool aborted = false;
#ifdef SHADERTOY_CORE_CONTEXT
    // for WebGL 2, current until it is reset (destroyed before hostState)
    std::optional<OFX::OGLCoreContext::Scope> coreContext;
#endif
    RenderObjects objects; // (destroyed before coreContext)
#ifdef SHADERTOY_CORE_CONTEXT
    const auto failSharedImages = [&]() {
                                      objects.release();
                                      coreContext.reset(); // the host's context is current when its functions are called
                                      shadertoy->sharedImagesFailed = true;
                                      setPersistentMessage(OFX::Message::eMessageError, "", "Shader Language WebGL 2: the images can't be shared with the OpenGL context that renders the shader (there is not enough GPU memory, or an image is too large)");
                                      OFX::throwSuiteStatusException(kOfxStatFailed);
                                  };
    const auto enterCoreContext = [&]() {
                                      coreContext.emplace(*shadertoy->coreContext);
                                      if (!*coreContext) {
                                          failSharedImages();
                                      }
                                  };
    if (!isWebGL2) {
        shadertoy->releaseCoreContext();
    } else {
        if (!shadertoy->coreContext) {
            shadertoy->coreContext = OFX::OGLCoreContext::create();
        }
        if (!shadertoy->coreContext) {
            setPersistentMessage(OFX::Message::eMessageError, "", "Shader Language WebGL 2 needs an OpenGL 3.3 context, and macOS could not create it");
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
        aborted = abort(); // (not asked again before the end of the render)
        enterCoreContext();
    }
    const bool isCoreContext = isWebGL2;
#else
    const bool isCoreContext = false;
#endif
    // In a context of ours, the textures of the host are not available: they are copied through shared images
    [[maybe_unused]] const bool copyTextures = args.openGLEnabled && isCoreContext;
    const bool offScreen = !args.openGLEnabled || isCoreContext;

    {
        std::lock_guard<std::mutex> lock(_rendererInfoMutex);
        if ( _rendererInfo.empty() ) {
            _rendererInfo = rendererInfo();
        }
    }


    // compile and link the shader if necessary
    bool imageShaderParamsUpdated = false;
    // The messages of a failed compilation are posted after the lock is released: sendMessage()
    // may wait for the host's main thread, which may be waiting for this lock in changedParam()
    // (C++ Core Guidelines CP.22: never call unknown code while holding a lock).
    std::string compileError; // set on failure; "" if there is no compiler log to show
    std::string compileMessage; // the persistent message
    bool compileFailed = false;
    do {
        std::lock_guard<std::mutex> lock(_imageShaderMutex);
        contextData->imageShaderID = imageShaderID;
        contextData->imageShaderUniformsID = imageShaderUniformsID;

        if (!mustRecompile && !shadertoy->program) {
            // The last compilation of this shader failed on this context, and imageShaderID
            // was already updated, so it will not be recompiled: fail instead of rendering
            // with an invalid program (which would produce garbage that may be cached).
            compileFailed = true;
            compileMessage = shadertoy->error;
            break;
        }
        if (mustRecompile) {
            if (shadertoy->program) {
                glDeleteProgram(shadertoy->program);
                shadertoy->program = 0;
            }
            shadertoy->language = language;
            shadertoy->error.clear();
            int major, minor;
            getGlVersion(&major, &minor);
            bool canWebGL2 = (major > 3) || ( (major == 3) && (minor >= 3) );
#if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
            canWebGL2 = canWebGL2 && glGenVertexArrays && glBindVertexArray && glDeleteVertexArrays; // (loaded in contextAttached())
#endif
            if (isWebGL2 && !canWebGL2) {
                compileFailed = true;
                shadertoy->error = compileMessage = "Shader Language WebGL 2 needs OpenGL 3.3 or later, and this is OpenGL " +
                                                    unsignedToString( (unsigned int)major ) + '.' + unsignedToString( (unsigned int)minor );
                break;
            }
            const std::string fsSource = imageShaderSource(source, language);
            std::string errstr;
            const char* fragmentShader = fsSource.c_str();
            if ( !compileProgram(shadertoy, fragmentShader, errstr) ) {
                compileFailed = true;
                const std::string hint = getLanguageHint(source, errstr, language);
                compileMessage = "Failed to compile and link program";
                if ( !hint.empty() ) {
                    compileMessage += ": " + hint;
                }
                shadertoy->error = compileMessage;
                compileError = ( hint.empty() ? std::string() : (hint + "\n\n") ) + errstr;
                break;
            }
            // (if the source was compiled again meanwhile, the next render does this)
            const bool isLatest = (imageShaderID == _imageShaderID);
            if (updateParams && isLatest && _imageShaderUpdateParams) { // (updateExtra() may have reset it meanwhile)
                listShaderParams(shadertoy->program, fragmentShader, isWebGL2, bbox, _imageShaderParams);
                imageShaderParamsUpdated = true;
            }

            // Note: InstanceChanged is (illegally) triggered at the end of render() using:
            // _imageShaderParamsUpdated->setValue( !_imageShaderParamsUpdated->getValueAtTime(time) );
            // (setValue is normally not authorized from render())
            // Mark that setValue has to be called at the end of render():
            if (isLatest) {
                _imageShaderCompiled = true; // (else leave it: another render may have compiled the latest source)
            }
        }
        if (mustRecompile || uniformsChanged) {
            std::fill(shadertoy->iParamLoc, shadertoy->iParamLoc + NBUNIFORMS, -1);
            for (unsigned i = 0; i < paramCount; ++i) {
                if ( !paramValues[i].name.empty() ) {
                    shadertoy->iParamLoc[i] = glGetUniformLocation( shadertoy->program, paramValues[i].name.c_str() );
                }
            }
        }
    } while (false);
    if (compileFailed) {
#ifdef SHADERTOY_CORE_CONTEXT
        coreContext.reset(); // the host's context is current when its functions are called
#endif
        setPersistentMessage(OFX::Message::eMessageError, "", compileMessage);
        if ( !compileError.empty() ) {
            sendMessage( OFX::Message::eMessageError, "", compileError.c_str() );
        }
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
    glCheckError();

#ifdef USE_OPENGL
    GLuint dstFrameBuffer = 0;
    GLuint dstTarget = GL_TEXTURE_2D;
    GLuint dstIndex = 0;
#endif
#ifdef SHADERTOY_CORE_CONTEXT
    GLint hostViewport[4] = {0, 0, w, h};
    if (copyTextures) {
        coreContext.reset(); // the host's context is current for these copies
        glGetIntegerv(GL_VIEWPORT, hostViewport);
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if ( src[i].get() && (shadertoy->iChannelLoc[i] >= 0) ) {
                // half floats hold 8-bit values exactly
                const OFX::OGLSharedImage::FormatEnum sharedFormat = (type == GL_UNSIGNED_BYTE) ? OFX::OGLSharedImage::eFormatHalf : OFX::OGLSharedImage::eFormatFloat;
                if (!shadertoy->srcShared[i]) {
                    shadertoy->srcShared[i].emplace();
                }
                if ( !shadertoy->srcShared[i]->copyFromHost(sharedFormat, srcTarget[i], srcIndex[i]) ) {
                    failSharedImages();
                }
            } else {
                shadertoy->srcShared[i].reset();
            }
            srcTarget[i] = GL_TEXTURE_2D;
            srcIndex[i] = 0;
        }
        enterCoreContext();
    }
#endif
    if (offScreen) {
        // (OpenGL off-screen rendering or OSMesa)
        // load the source image into a texture
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glActiveTexture(GL_TEXTURE0);

#ifdef USE_OPENGL
        // create a framebuffer to render to (OpenGL off-screen rendering only)
        // see https://www.khronos.org/opengl/wiki/Framebuffer_Object_Extension_Examples
        OfxRectI dstBounds = dst->getBounds();
#     ifdef SHADERTOY_CORE_CONTEXT
        if (copyTextures) {
            dstTarget = GL_TEXTURE_RECTANGLE_ARB;
            if (!shadertoy->dstShared) {
                shadertoy->dstShared.emplace();
            }
            if ( shadertoy->dstShared->setSize(OFX::OGLSharedImage::eFormatFloat, w, h) ) {
                dstIndex = objects.add( shadertoy->dstShared->createTexture() );
            }
            if (dstIndex == 0) {
                failSharedImages();
            }
        } else
#     endif
        {
            dstIndex = objects.newTexture();
            assert(dstIndex > 0);
            glBindTexture(dstTarget, dstIndex);
            glTexImage2D(dstTarget, 0, textureInternalFormat(GL_RGBA, type), dstBounds.x2 - dstBounds.x1,
                         dstBounds.y2 - dstBounds.y1, 0, GL_RGBA, type, NULL);
        }
        //-------------------------
        dstFrameBuffer = objects.newFramebuffer();
        glBindFramebuffer(GL_FRAMEBUFFER, dstFrameBuffer);
        //Attach 2D texture to this FBO
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, dstTarget, dstIndex, 0);
        //-------------------------
        // Optional: also create a depth texture and attach it to GL_DEPTH_ATTACHMENT here
#     ifdef USE_DEPTH
        const GLuint dstDepthBuffer = objects.newRenderbuffer();
        glBindRenderbuffer(GL_RENDERBUFFER_EXT, dstDepthBuffer);
        glRenderbufferStorage(GL_RENDERBUFFER_EXT, GL_DEPTH_COMPONENT24, dstBounds.x2 - dstBounds.x1, dstBounds.y2 - dstBounds.y1);
        //-------------------------
        //Attach depth buffer to FBO
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, dstDepthBuffer);
#     endif
        //-------------------------
        //Does the GPU support current FBO configuration?
        GLenum status;
        status = glCheckFramebufferStatus(GL_FRAMEBUFFER_EXT);
        switch(status) {
        case GL_FRAMEBUFFER_COMPLETE:
            DPRINT( ("TestOpenGL: framebuffer attachment complete!\n") );
            break;
        default:
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
        //-------------------------
        //and now you can render to GL_TEXTURE_2D
        GLenum buf = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &buf);

        glCheckError();
#endif

        // Non-power-of-two textures are supported if the GL version is 2.0 or greater, or if the implementation exports the GL_ARB_texture_non_power_of_two extension. (Mesa does, of course)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if ( src[i].get() && (shadertoy->iChannelLoc[i] >= 0) ) {
                srcIndex[i] = objects.newTexture();
                glBindTexture(srcTarget[i], srcIndex[i]);
                // legacy mipmap generation was replaced by glGenerateMipmap from GL_ARB_framebuffer_object (see below)
                if ( ( (filter[i] == eFilterMipmap) || (filter[i] == eFilterAnisotropic) ) && !supportsMipmap ) {
                    DPRINT( ("Shadertoy: legacy mipmap generation!\n") );
                    // this must be done before glTexImage2D
                    glHint(GL_GENERATE_MIPMAP_HINT, GL_NICEST);
                    // requires extension GL_SGIS_generate_mipmap or OpenGL 1.4.
                    glTexParameteri(srcTarget[i], GL_GENERATE_MIPMAP, GL_TRUE); // Allocate the mipmaps
                }
#ifdef SHADERTOY_CORE_CONTEXT
                if (copyTextures) {
                    if ( !shadertoy->srcShared[i]->copyToTexture( srcTarget[i], textureInternalFormat(GL_RGBA, type) ) ) {
                        failSharedImages();
                    }
                } else if (isCoreContext && format == GL_ALPHA) {
                    // no alpha-only textures in a core-profile context: a red one, read as an alpha-only one
                    const GLint swizzle[] = {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED};
                    glTexParameteriv(srcTarget[i], GL_TEXTURE_SWIZZLE_RGBA, swizzle);
                    loadTexture(srcTarget[i], (type == GL_FLOAT) ? GL_R32F : (type == GL_UNSIGNED_SHORT) ? GL_R16 : GL_R8, GL_RED, type, *srcImage[i]);
                } else
#endif
                loadTexture(srcTarget[i], textureInternalFormat(format, type), format, type, *srcImage[i]);
                glBindTexture(srcTarget[i], 0);
            }
        }
        glCheckError();
    }

    bool haveAniso = contextData->haveAniso;
    float maxAnisoMax = contextData->maxAnisoMax;

#ifdef USE_OPENGL
    // the textures of the host (destroyed before hostState). All are saved before one is changed: two channels may have
    // the same texture
    std::optional<HostTextureSaver> hostTextures[NBINPUTS];
    if (!offScreen) {
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if ( src[i].get() && (shadertoy->iChannelLoc[i] >= 0) ) {
                hostTextures[i].emplace(srcTarget[i], srcIndex[i], haveAniso);
            }
        }
    }
#endif

#ifdef USE_OPENGL
    if (offScreen) {
        // (OpenGL off-screen rendering only)
        glBindFramebuffer(GL_FRAMEBUFFER, dstFrameBuffer);
        glViewport(0, 0, w, h);
    }
#endif

    //--------------------------------------------
    // START of the actual OpenGL rendering code

    if (!isWebGL2) {
        // setup the projection
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, w, 0, h, -1, 1);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }
    glClear(GL_DEPTH_BUFFER_BIT); // does not hurt, even if there is no Z-buffer (Sony Catalyst)
    glCheckError();

    glUseProgram(shadertoy->program);
    glCheckError();

    // Uniform locations may be -1 if the Uniform was optimised out by the compîler.
    // see https://www.opengl.org/wiki/GLSL_:_common_mistakes#glGetUniformLocation_and_glGetActiveUniform
    if (shadertoy->iResolutionLoc >= 0) {
        double width = dstBoundsFull.x2 - dstBoundsFull.x1;
        double height = dstBoundsFull.y2 - dstBoundsFull.y1;
        // last coord is 1.
        // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderPassRenderer.m#L329
        glUniform3f (shadertoy->iResolutionLoc, (GLfloat)width, (GLfloat)height, (GLfloat)1.f);
    }
    if (shadertoy->iTimeLoc >= 0) {
        glUniform1f (shadertoy->iTimeLoc, t);
    }
    if (shadertoy->iTimeDeltaLoc >= 0) {
        glUniform1f (shadertoy->iTimeDeltaLoc, (GLfloat)(1. / fps)); // is that it?
    }
    if (shadertoy->iFrameRateLoc >= 0) {
        glUniform1f (shadertoy->iFrameRateLoc, (GLfloat)fps);
    }
    if (shadertoy->iFrameLoc >= 0) {
        // iFrame is an int: glUniform1f() is an error (GL_INVALID_OPERATION), which left it at 0
        glUniform1i (shadertoy->iFrameLoc, (GLint)std::floor(time));
    }
    if (shadertoy->iChannelTimeLoc >= 0) {
        GLfloat tv[NBINPUTS];
        std::fill(tv, tv + NBINPUTS, t);
        glUniform1fv(shadertoy->iChannelTimeLoc, NBINPUTS, tv);
    }
    if (shadertoy->iChannelResolutionLoc >= 0) {
        GLfloat rv[3 * NBINPUTS];
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if ( src[i].get() ) {
                OfxRectI srcBounds = src[i]->getBounds();
                rv[i * 3] = srcBounds.x2 - srcBounds.x1;
                rv[i * 3 + 1] = srcBounds.y2 - srcBounds.y1;
            } else {
                rv[i * 3] = rv[i * 3 + 1] = 0;
            }
            // last coord is 1.
            // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderPassRenderer.m#L329
            rv[i * 3 + 2] = 1;
        }
        glUniform3fv(shadertoy->iChannelResolutionLoc, NBINPUTS, rv);
    }
    if (shadertoy->iMouseLoc >= 0) {
        glUniform4fv(shadertoy->iMouseLoc, 1, mouse);
    }
    for (unsigned i = 0; i < paramCount; ++i) {
        const GLint location = shadertoy->iParamLoc[i];
        if (location >= 0) {
            const ParamValue& p = paramValues[i];
            switch (p.type) {
            case eUniformTypeNone:
                break;
            case eUniformTypeBool:
            case eUniformTypeInt:
                glUniform1i(location, p.i);
                break;
            case eUniformTypeFloat:
                glUniform1f(location, (GLfloat)p.f[0]);
                break;
            case eUniformTypeVec2:
                glUniform2f(location, (GLfloat)p.f[0], (GLfloat)p.f[1]);
                break;
            case eUniformTypeVec3:
                glUniform3f(location, (GLfloat)p.f[0], (GLfloat)p.f[1], (GLfloat)p.f[2]);
                break;
            case eUniformTypeVec4:
                glUniform4f(location, (GLfloat)p.f[0], (GLfloat)p.f[1], (GLfloat)p.f[2], (GLfloat)p.f[3]);
                break;
            }
        }
    }
    glCheckError();
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        glActiveTexture(GL_TEXTURE0 + i);
        if (shadertoy->iChannelLoc[i] >= 0) {
            // also without an image: the channel then reads black (no texture is bound to its unit), not iChannel0
            glUniform1i(shadertoy->iChannelLoc[i], (GLint)i);
        }
        if ( src[i].get() && (shadertoy->iChannelLoc[i] >= 0) ) {
            glBindTexture(srcTarget[i], srcIndex[i]);
            if (!isWebGL2) {
                glEnable(srcTarget[i]); // (only for the fixed-function pipeline)
            }

            if (srcTarget[i] == GL_TEXTURE_2D) {
                // every mipmap level (a host may allow only the first one in its textures)
                glTexParameteri(srcTarget[i], GL_TEXTURE_BASE_LEVEL, 0);
                glTexParameteri(srcTarget[i], GL_TEXTURE_MAX_LEVEL, 1000);
            }
            // GL_ARB_framebuffer_object
            // https://www.opengl.org/wiki/Common_Mistakes#Automatic_mipmap_generation
            if ( ( (filter[i] == eFilterMipmap) || (filter[i] == eFilterAnisotropic) ) && supportsMipmap ) {
                if (!isCoreContext) {
                    glHint(GL_GENERATE_MIPMAP_HINT, GL_NICEST);
                }
#if GL_ARB_framebuffer_object || defined(GL_GLEXT_FUNCTION_POINTERS)
                glGenerateMipmap(GL_TEXTURE_2D);  //Generate mipmaps now!!!
#else
                glGenerateMipmapEXT(GL_TEXTURE_2D);  //Generate mipmaps now!!!
#endif
                glCheckError();
            }
            GLint min_filter = GL_NEAREST;
            GLint mag_filter = GL_NEAREST;
            switch (filter[i]) {
            case eFilterNearest:
                min_filter = GL_NEAREST;
                mag_filter = GL_NEAREST;
                break;
            case eFilterLinear:
                min_filter = GL_LINEAR;
                mag_filter = GL_LINEAR;
                break;
            case eFilterMipmap:
                min_filter = GL_LINEAR_MIPMAP_LINEAR;
                mag_filter = GL_LINEAR;
                break;
            case eFilterAnisotropic:
                min_filter = GL_LINEAR_MIPMAP_LINEAR;
                mag_filter = GL_LINEAR;
                break;
            }
            if (haveAniso) {
                glTexParameterf(srcTarget[i], GL_TEXTURE_MAX_ANISOTROPY_EXT, (filter[i] == eFilterAnisotropic) ? maxAnisoMax : 1.f);
            }
            glTexParameteri(srcTarget[i], GL_TEXTURE_MIN_FILTER, min_filter);
            glTexParameteri(srcTarget[i], GL_TEXTURE_MAG_FILTER, mag_filter);

            GLint wrapst = (wrap[i] == eWrapClamp) ? GL_CLAMP_TO_EDGE : ( (wrap[i] == eWrapMirror) ? GL_MIRRORED_REPEAT : GL_REPEAT );
            glTexParameteri(srcTarget[i], GL_TEXTURE_WRAP_S, wrapst);
            glTexParameteri(srcTarget[i], GL_TEXTURE_WRAP_T, wrapst);

            // The texture parameters vflip and srgb [default = false] should be handled by the reader
        } else {
            glBindTexture(srcTarget[i], 0);
        }
    }
    glCheckError();
    if (shadertoy->iDateLoc >= 0) {
        glUniform4fv(shadertoy->iDateLoc, 1, date);
    }
    if (shadertoy->iSampleRateLoc >= 0) {
        glUniform1f(shadertoy->iSampleRateLoc, 44100);
    }
    if (shadertoy->ifFragCoordOffsetUniformLoc >= 0) {
        glUniform2f(shadertoy->ifFragCoordOffsetUniformLoc, renderWindow.x1 - dstBoundsFull.x1, renderWindow.y1 - dstBoundsFull.y1);
        //DPRINT(("offset=%d,%d\n",(int)(renderWindow.x1 - dstBoundsFull.x1), (int)(renderWindow.y1 - dstBoundsFull.y1)));
    }
    if (shadertoy->iRenderScaleLoc >= 0) {
        glUniform2f(shadertoy->iRenderScaleLoc, (GLfloat)rs.x, (GLfloat)rs.y);
    }
    if (shadertoy->iChannelOffsetLoc >= 0) {
        GLfloat rv[2 * NBINPUTS];
        if ( src[0].get() ) {
            OfxRectI srcBounds = src[0]->getBounds();
            rv[0] = (GLfloat)srcBounds.x1;
            rv[1] = (GLfloat)srcBounds.y1;
        } else {
            rv[0] = 0;
            rv[1] = 0;
        }
        for (unsigned i = 1; i < NBINPUTS; ++i) {
            if ( src[i].get() ) {
                OfxRectI srcBounds = src[i]->getBounds();
                rv[i * 2] = srcBounds.x1 - rv[0];
                rv[i * 2 + 1] = srcBounds.y1 - rv[1];
            } else {
                rv[i * 2] = rv[i * 2 + 1] = 0;
            }
        }
        glUniform2fv(shadertoy->iChannelOffsetLoc, NBINPUTS, rv);
    }
    glCheckError();

#ifdef USE_OSMESA
    glPushAttrib(GL_ALL_ATTRIB_BITS); // (with OpenGL, see hostState)
#endif
    glDisable(GL_BLEND);
# ifdef USE_DEPTH
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
# else
    glDisable(GL_DEPTH_TEST);
#endif
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glCheckError();

    // Are your images pretty large? Maybe one approach would to render the scene in tiled chunks.
    // For example, divide the window into an NxM grid of tiles, then render the scene into each tile with glScissor.
    // After rendering each tile, check if there's user input and abort drawing the grid if needed.
    // Ideally the tile size should be a multiple of llvmpipe's tile size which is 64x64.
    // llvmpipe employs multiple threads to process tiles in parallel so your tiles should probably
    // be 128x128 for 4 cores, 256x128 for 8 cores, etc.
    int tile_w;
    int tile_h;
#ifdef USE_OSMESA
    glEnable(GL_SCISSOR_TEST); // for Mesa tiled rendering only
    {
        // at least 1: a host may report 0 CPUs, and log(0) = -inf would be converted to int
        unsigned int nCPUs = (std::max)(1u, OFX::MultiThread::getNumCPUs());
        // - take the square root of nCPUs
        // - compute the next closest power of two -> this gives the number of tiles for the x dimension
        int pow2_x = (int)std::ceil(std::log( std::sqrt(nCPUs) ) / OFXS_LN2);
        tile_w = 64 * (1 << pow2_x);
        // - compute the next power of two for the other side
        int pow2_y = (int)std::ceil(std::log( nCPUs / (double)(1 << pow2_x) ) / OFXS_LN2);
        tile_h = 64 * (1 << pow2_y);
        //DPRINT( ("Shadertoy: tile size: %d %d for %d CPUs\n", tile_w, tile_h, nCPUs) );
    }
#else
    tile_w = w;
    tile_h = h;
#endif


    // WebGL 2: the vertices have no data, in a vertex array of our own (a host may have left arrays enabled in its own)
    GLuint vertexArray = 0;
    GLint previousVertexArray = 0;
    if (isWebGL2) {
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVertexArray);
        glGenVertexArrays(1, &vertexArray);
        glBindVertexArray(vertexArray);
    }
    const auto hostAborts = [&]() {
#ifdef SHADERTOY_CORE_CONTEXT
                                if (coreContext) {
                                    return false; // (the host's context is not current)
                                }
#endif

                                return abort();
                            };
    aborted = aborted || hostAborts();
    for (int y1 = 0; y1 < h && !aborted; y1 += tile_h) {
        for (int x1 = 0; x1 < w && !aborted; x1 += tile_w) {
#ifdef DEBUG_TIME
            struct timeval t1, t2;
            gettimeofday(&t1, NULL);
#endif
            glScissor(x1, y1, tile_w, tile_h);
            if (isWebGL2) {
                glDrawArrays(GL_TRIANGLES, 0, 3);
            } else {
                glBegin(GL_QUADS);
                glVertex2f(0, 0);
                glVertex2f(0, h);
                glVertex2f(w, h);
                glVertex2f(w, 0);
                glEnd();
            }
            aborted = hostAborts();
#ifdef USE_OSMESA
            // render the tile if we are using osmesa
            if (!aborted) {
                glFlush(); // waits until commands are submitted but does not wait for the commands to finish executing
            }
#endif
#ifdef DEBUG_TIME
            gettimeofday(&t2, NULL);
            DPRINT( ( "rendering tile: %d %d %d %d took %d us\n", x1, y1, tile_w, tile_h, 1000000 * (t2.tv_sec - t1.tv_sec) + (t2.tv_usec - t1.tv_usec) ) );
#endif
        }
    }
    if (aborted) {
        DPRINT( ("Shadertoy: aborted!\n") );
    }
    if (isWebGL2) {
        glBindVertexArray( (GLuint)previousVertexArray );
        glDeleteVertexArrays(1, &vertexArray);
    }
    glCheckError();

    for (unsigned i = 0; i < NBINPUTS; ++i) {
        if (shadertoy->iChannelLoc[i] >= 0) {
            glActiveTexture(GL_TEXTURE0 + i);
            glBindTexture(srcTarget[i], 0);
        }
    }
    glCheckError();

    glUseProgram(0);
    glCheckError();

    // done; clean up.
#ifdef USE_OSMESA
    glPopAttrib();
#endif

#ifdef DEBUG_OPENGL_BITS
    {
        GLint r, g, b, a, d;
        glGetIntegerv(GL_RED_BITS, &r);
        glGetIntegerv(GL_GREEN_BITS, &g);
        glGetIntegerv(GL_BLUE_BITS, &b);
        glGetIntegerv(GL_ALPHA_BITS, &a);
        glGetIntegerv(GL_DEPTH_BITS, &d);
        DPRINT( ("channel sizes: %d %d %d %d\n", r, g, b, a) );
        DPRINT( ("depth bits %d\n", d) );
    }
#endif

    // END of the actual OpenGL rendering code
    //--------------------------------------------

    if (offScreen) {
        // (OpenGL off-screen rendering or OSMesa)
        /* This is very important!!!
         * Make sure buffered commands are finished!!!
         */
        if (!aborted) {
            glFlush(); // waits until commands are submitted but does not wait for the commands to finish executing
            if (!copyTextures) {
                glFinish(); // waits for all previously submitted commands to complete executing
            }
        }
        glCheckError();

#ifdef USE_OPENGL
        // (OpenGL off-screen rendering only)
        // Read back the framebuffer content (OpenGL off-screen rendering only)
        if (!aborted && !copyTextures) {
            // Copy pixels back into the destination.
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGBA, type, rgba.empty() ? dstImage->getPixelAddress(renderWindow.x1, renderWindow.y1) : rgba.data());
        }

#endif
        objects.release();
        glCheckError();
#ifdef SHADERTOY_CORE_CONTEXT
        if (coreContext) {
            coreContext.reset();
            aborted = aborted || abort();
        }
        if (!aborted && copyTextures) {
            if ( !shadertoy->dstShared->copyToHost(hostViewport[0], hostViewport[1]) ) {
                failSharedImages();
            }
            if (shadertoy->sharedImagesFailed) {
                shadertoy->sharedImagesFailed = false;
                clearPersistentMessage();
            }
        }
#endif
        if ( !aborted && dstImage && !rgba.empty() ) {
            copyToImage(rgba, renderWindow, dstImage);
        }
    }

#ifdef USE_OSMESA
    // detach the buffer and make osmesa available for other renders
    osmesaReleaser.release();
#endif // ifdef USE_OSMESA
#ifdef DEBUG_TIME
    gettimeofday(&t2, NULL);
    DPRINT( ( "rendering took %d us\n", 1000000 * (t2.tv_sec - t1.tv_sec) + (t2.tv_usec - t1.tv_usec) ) );
#endif
    if (imageShaderParamsUpdated) {
        // Note: InstanceChanged is (illegally) triggered at the end of render() using:
        _imageShaderParamsUpdated->setValue( !_imageShaderParamsUpdated->getValueAtTime(time) );
        // (setValue is normally not authorized from render())
    }
} // ShadertoyPlugin::RENDERFUNC

/*
 * Action called when an effect has just been attached to an OpenGL
 * context.
 *
 * The purpose of this action is to allow a plugin to set up any data it may need
 * to do OpenGL rendering in an instance. For example...
 *  - allocate a lookup table on a GPU,
 *  - create an openCL or CUDA context that is bound to the host's OpenGL
 *    context so it can share buffers.
 */
void*
ShadertoyPlugin::contextAttached(bool createContextData)
{
#ifdef DEBUG
    DPRINT( ( "GL_RENDERER   = %s\n", (char *) glGetString(GL_RENDERER) ) );
    DPRINT( ( "GL_VERSION    = %s\n", (char *) glGetString(GL_VERSION) ) );
    DPRINT( ( "GL_VENDOR     = %s\n", (char *) glGetString(GL_VENDOR) ) );
    DPRINT( ( "GL_SHADING_LANGUAGE_VERSION = %s\n", (char *) glGetString(GL_SHADING_LANGUAGE_VERSION) ) );
#ifdef DEBUG
    DPRINT( ( "GL_EXTENSIONS =" ) );
    const char *s = (const char*)glGetString(GL_EXTENSIONS);
    unsigned p = 0, end = 0;
    char elem[1024];
    while (s[p]) {
        while ( s[p] && isspace(s[p]) ) {
            ++p;
        }
        end = p;
        while ( s[end] && !isspace(s[end]) ) {
            ++end;
        }
        if (end != p) {
            assert( (end - p) < (sizeof(elem) - 1) );
            std::copy(s + p, s + end, elem);
            elem[end - p] = 0;
            DPRINT( ( " %s", elem ) );
        }
        p = end;
    }
    DPRINT( ( "\n" ) );
#endif

#endif

    // Non-power-of-two textures are supported if the GL version is 2.0 or greater, or if the implementation exports the GL_ARB_texture_non_power_of_two extension. (Mesa does, of course)
    int major, minor;
    getGlVersion(&major, &minor);
    std::string glVersion = unsignedToString((unsigned int)major) + '.' + unsignedToString((unsigned int)minor);
    if (major == 0) {
        sendMessage(OFX::Message::eMessageError, "", "Can not render: glGetString(GL_VERSION) failed.");
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }
    if (major < 2) {
        if ( !glutExtensionSupported("GL_ARB_texture_non_power_of_two") ) {
            sendMessage(OFX::Message::eMessageError, "", "Can not render: OpenGL 2.0 or GL_ARB_texture_non_power_of_two is required (this is OpenGL " + glVersion + ").");
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
    }
    // Shadertoy requirements:
    // GL_VERSION_3_0 or GL_EXT_framebuffer_object or GL_ARB_framebuffer_object
    // GL_VERSION_2_0 or GL_ARB_shader_objects
    // GL_VERSION_2_0 or GL_ARB_vertex_shader
    // GL_VERSION_1_5 or GL_ARB_vertex_buffer_object
    // GL_VERSION_1_3 or GL_ARB_multitexture

    if (major < 3) {
        // GL_VERSION_3_0 or GL_EXT_framebuffer_object or GL_ARB_framebuffer_object
        if ( !glutExtensionSupported("GL_EXT_framebuffer_object") &&
             !glutExtensionSupported("GL_ARB_framebuffer_object") ) {
            sendMessage(OFX::Message::eMessageError, "", "Can not render: OpenGL 3.0 or GL_EXT_framebuffer_object or GL_ARB_framebuffer_object is required (this is OpenGL " + glVersion + ").");
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
       if ( (major == 2) && (minor < 1) ) {
           // GL_VERSION_2_0 or GL_ARB_shader_objects
           // GL_VERSION_2_0 or GL_ARB_vertex_shader
           if ( !glutExtensionSupported("GL_ARB_shader_objects") ||
                !glutExtensionSupported("GL_ARB_vertex_shader") ) {
               sendMessage(OFX::Message::eMessageError, "", "Can not render: OpenGL 2.0 or GL_ARB_shader_objects and GL_ARB_vertex_shader is required for GLSL support (this is OpenGL " + glVersion + ").");
               OFX::throwSuiteStatusException(kOfxStatFailed);
           }
           if ( (major == 1) && (minor < 5) ) {
               // GL_VERSION_1_5 or GL_ARB_vertex_buffer_object
               if ( !glutExtensionSupported("GL_ARB_vertex_buffer_object") ) {
                   sendMessage(OFX::Message::eMessageError, "", "Can not render: OpenGL 1.5 or GL_ARB_vertex_buffer_object is required (this is OpenGL " + glVersion + ").");
                   OFX::throwSuiteStatusException(kOfxStatFailed);
               }
           }

        }
    }

#ifdef USE_OPENGL
#ifdef DEBUG
    if (OFX::getImageEffectHostDescription()->isNatron && !createContextData) {
        DPRINT( ("ERROR: Natron did not ask to create context data\n") );
    }
#endif
    OpenGLContextData* contextData = &_openGLContextData;
    assert(contextData->imageShader);
    if (createContextData) {
        contextData = new OpenGLContextData;
        contextData->imageShader = new ShadertoyShader;
    }
    assert(contextData->imageShader);
    // force recompiling the shader
    contextData->imageShaderID = 0;
    contextData->imageShaderUniformsID = 0;
    contextData->haveAniso = glutExtensionSupported("GL_EXT_texture_filter_anisotropic");
    if (contextData->haveAniso) {
        GLfloat MaxAnisoMax;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &MaxAnisoMax);
        contextData->maxAnisoMax = MaxAnisoMax;
        DPRINT( ("GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT = %f\n", contextData->maxAnisoMax) );
    } else {
        contextData->maxAnisoMax = 1.;
    }
#else
    assert(!createContextData); // context data is handled differently in CPU rendering
#endif

#if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )
    if (glGenVertexArrays == NULL) {
        // Vertex arrays (only for WebGL 2, which needs OpenGL 3.3)
        // GL_VERSION_3_0 or GL_ARB_vertex_array_object
        glBindVertexArray = (PFNGLBINDVERTEXARRAYPROC)getProcAddress("glBindVertexArray");
        glDeleteVertexArrays = (PFNGLDELETEVERTEXARRAYSPROC)getProcAddress("glDeleteVertexArrays");
        glGenVertexArrays = (PFNGLGENVERTEXARRAYSPROC)getProcAddress("glGenVertexArrays");
    }
    if (glCreateProgram == NULL) {
        // Program
        // GL_VERSION_2_0 or (GL_ARB_shader_objects and GL_ARB_vertex_shader)
        glCreateProgram = (PFNGLCREATEPROGRAMPROC)getProcAddress("glCreateProgram", "glCreateProgramObjectARB"); // ARB_shader_objects
        glDeleteProgram = (PFNGLDELETEPROGRAMPROC)getProcAddress("glDeleteProgram", "glDeleteObjectARB"); // ARB_shader_objects
        glUseProgram = (PFNGLUSEPROGRAMPROC)getProcAddress("glUseProgram", "glUseProgramObjectARB"); // ARB_shader_objects
        glAttachShader = (PFNGLATTACHSHADERPROC)getProcAddress("glAttachShader", "glAttachObjectARB"); // ARB_shader_objects
        glDetachShader = (PFNGLDETACHSHADERPROC)getProcAddress("glDetachShader", "glDetachObjectARB"); // ARB_shader_objects
        glLinkProgram = (PFNGLLINKPROGRAMPROC)getProcAddress("glLinkProgram", "glLinkProgramARB"); // ARB_shader_objects
        glGetProgramiv = (PFNGLGETPROGRAMIVPROC)getProcAddress("glGetProgramiv", "glGetObjectParameterivARB"); // ARB_shader_objects
        glGetProgramInfoLog = (PFNGLGETPROGRAMINFOLOGPROC)getProcAddress("glGetProgramInfoLog", "glGetInfoLogARB"); // ARB_shader_objects
        glGetShaderInfoLog = (PFNGLGETSHADERINFOLOGPROC)getProcAddress("glGetShaderInfoLog", "glGetInfoLogARB"); // ARB_shader_objects
        glGetUniformLocation = (PFNGLGETUNIFORMLOCATIONPROC)getProcAddress("glGetUniformLocation", "glGetUniformLocationARB"); // ARB_shader_objects
        glGetUniformfv = (PFNGLGETUNIFORMFVPROC)getProcAddress("glGetUniformfv", "glGetUniformfvARB"); // ARB_shader_objects
        glGetUniformiv = (PFNGLGETUNIFORMIVPROC)getProcAddress("glGetUniformiv", "glGetUniformivARB"); // ARB_shader_objects
        glUniform1i = (PFNGLUNIFORM1IPROC)getProcAddress("glUniform1i", "glUniform1iARB"); // ARB_shader_objects
        glUniform2i = (PFNGLUNIFORM2IPROC)getProcAddress("glUniform2i", "glUniform2iARB"); // ARB_shader_objects
        glUniform3i = (PFNGLUNIFORM3IPROC)getProcAddress("glUniform3i", "glUniform3iARB"); // ARB_shader_objects
        glUniform4i = (PFNGLUNIFORM4IPROC)getProcAddress("glUniform4i", "glUniform4iARB"); // ARB_shader_objects
        glUniform1iv = (PFNGLUNIFORM1IVPROC)getProcAddress("glUniform1iv", "glUniform1ivARB"); // ARB_shader_objects
        glUniform2iv = (PFNGLUNIFORM2IVPROC)getProcAddress("glUniform2iv", "glUniform2ivARB"); // ARB_shader_objects
        glUniform3iv = (PFNGLUNIFORM3IVPROC)getProcAddress("glUniform3iv", "glUniform3ivARB"); // ARB_shader_objects
        glUniform4iv = (PFNGLUNIFORM4IVPROC)getProcAddress("glUniform4iv", "glUniform4ivARB"); // ARB_shader_objects
        glUniform1f = (PFNGLUNIFORM1FPROC)getProcAddress("glUniform1f", "glUniform1fARB"); // ARB_shader_objects
        glUniform2f = (PFNGLUNIFORM2FPROC)getProcAddress("glUniform2f", "glUniform2fARB"); // ARB_shader_objects
        glUniform3f = (PFNGLUNIFORM3FPROC)getProcAddress("glUniform3f", "glUniform3fARB"); // ARB_shader_objects
        glUniform4f = (PFNGLUNIFORM4FPROC)getProcAddress("glUniform4f", "glUniform4fARB"); // ARB_shader_objects
        glUniform1fv = (PFNGLUNIFORM1FVPROC)getProcAddress("glUniform1fv", "glUniform1fvARB"); // ARB_shader_objects
        glUniform2fv = (PFNGLUNIFORM2FVPROC)getProcAddress("glUniform2fv", "glUniform2fvARB"); // ARB_shader_objects
        glUniform3fv = (PFNGLUNIFORM3FVPROC)getProcAddress("glUniform3fv", "glUniform3fvARB"); // ARB_shader_objects
        glUniform4fv = (PFNGLUNIFORM4FVPROC)getProcAddress("glUniform4fv", "glUniform4fvARB"); // ARB_shader_objects
        glUniformMatrix4fv = (PFNGLUNIFORMMATRIX4FVPROC)getProcAddress("glUniformMatrix4fv", "glUniformMatrix2fvARB"); // ARB_shader_objects
        glGetAttribLocation = (PFNGLGETATTRIBLOCATIONPROC)getProcAddress("glGetAttribLocation", "glGetAttribLocationARB"); // ARB_vertex_shader
        glVertexAttrib1f = (PFNGLVERTEXATTRIB1FPROC)getProcAddress("glVertexAttrib1f", "glVertexAttrib1fARB"); // ARB_vertex_shader
        glVertexAttrib1fv = (PFNGLVERTEXATTRIB1FVPROC)getProcAddress("glVertexAttrib1fv", "glVertexAttrib1fvARB"); // ARB_vertex_shader
        glVertexAttrib2fv = (PFNGLVERTEXATTRIB2FVPROC)getProcAddress("glVertexAttrib2fv", "glVertexAttrib2fvARB"); // ARB_vertex_shader
        glVertexAttrib3fv = (PFNGLVERTEXATTRIB3FVPROC)getProcAddress("glVertexAttrib3fv", "glVertexAttrib3fvARB"); // ARB_vertex_shader
        glVertexAttrib4fv = (PFNGLVERTEXATTRIB4FVPROC)getProcAddress("glVertexAttrib4fv", "glVertexAttrib4fvARB"); // ARB_vertex_shader
        glVertexAttribPointer = (PFNGLVERTEXATTRIBPOINTERPROC)getProcAddress("glVertexAttribPointer", "glVertexAttribPointerARB"); // ARB_vertex_shader
        glEnableVertexAttribArray = (PFNGLENABLEVERTEXATTRIBARRAYPROC)getProcAddress("glEnableVertexAttribArray", "glEnableVertexAttribArrayARB"); // ARB_vertex_shader
        glGetActiveAttrib = (PFNGLGETACTIVEATTRIBPROC)getProcAddress("glGetActiveAttrib", "glGetActiveAttribARB"); // ARB_vertex_shader
        glBindAttribLocation = (PFNGLBINDATTRIBLOCATIONPROC)getProcAddress("glBindAttribLocation", "glBindAttribLocationARB"); // ARB_vertex_shader
        glGetActiveUniform = (PFNGLGETACTIVEUNIFORMPROC)getProcAddress("glGetActiveUniform", "glGetActiveUniformARB"); // ARB_shader_objects

        // Shader
        // GL_VERSION_2_0 or ARB_shader_objects
        glCreateShader = (PFNGLCREATESHADERPROC)getProcAddress("glCreateShader", "glCreateShaderObjectARB"); // ARB_shader_objects
        glDeleteShader = (PFNGLDELETESHADERPROC)getProcAddress("glDeleteShader", "glDeleteObjectARB"); // ARB_shader_objects
        glShaderSource = (PFNGLSHADERSOURCEPROC)getProcAddress("glShaderSource", "glShaderSourceARB"); // ARB_shader_objects
        glCompileShader = (PFNGLCOMPILESHADERPROC)getProcAddress("glCompileShader", "glCompileShaderARB"); // ARB_shader_objects
        glGetShaderiv = (PFNGLGETSHADERIVPROC)getProcAddress("glGetShaderiv", "glGetObjectParameterivARB"); // ARB_shader_objects

        // VBO
        // GL_VERSION_1_5 or GL_ARB_vertex_buffer_object
        glGenBuffers = (PFNGLGENBUFFERSPROC)getProcAddress("glGenBuffers", "glGenBuffersEXT", "glGenBuffersARB"); // ARB_vertex_buffer_object
        glBindBuffer = (PFNGLBINDBUFFERPROC)getProcAddress("glBindBuffer", "glBindBufferEXT", "glBindBufferARB"); // ARB_vertex_buffer_object
        glBufferData = (PFNGLBUFFERDATAPROC)getProcAddress("glBufferData", "glBufferDataEXT", "glBufferDataARB"); // ARB_vertex_buffer_object

        // Multitexture
        // GL_VERSION_1_3 or GL_ARB_multitexture
        glActiveTexture = (PFNGLACTIVETEXTUREARBPROC)getProcAddress("glActiveTexture", "glActiveTextureARB");
        // GL_VERSION_1_3_DEPRECATED
        //glClientActiveTexture = (PFNGLCLIENTACTIVETEXTUREPROC)getProcAddress("glClientActiveTexture");
        //glMultiTexCoord2f = (PFNGLMULTITEXCOORD2FPROC)getProcAddress("glMultiTexCoord2f");

        // Framebuffers
        // GL_VERSION_3_0 or GL_EXT_framebuffer_object or GL_ARB_framebuffer_object
        //glIsFramebuffer = (PFNGLISFRAMEBUFFERPROC)getProcAddress("glIsFramebuffer", "glIsFramebufferEXT", "glIsFramebufferARB");
        glBindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)getProcAddress("glBindFramebuffer", "glBindFramebufferEXT", "glBindFramebufferARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glDeleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)getProcAddress("glDeleteFramebuffers", "glDeleteFramebuffersEXT", "glDeleteFramebuffersARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glGenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)getProcAddress("glGenFramebuffers", "glGenFramebuffersEXT", "glGenFramebuffersARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glCheckFramebufferStatus = (PFNGLCHECKFRAMEBUFFERSTATUSPROC)getProcAddress("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT", "glCheckFramebufferStatusARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        //glFramebufferTexture1D = (PFNGLFRAMEBUFFERTEXTURE1DPROC)getProcAddress("glFramebufferTexture1D", "glFramebufferTexture1DEXT", "glFramebufferTexture1DARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glFramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)getProcAddress("glFramebufferTexture2D", "glFramebufferTexture2DEXT", "glFramebufferTexture2DARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        //glFramebufferTexture3D = (PFNGLFRAMEBUFFERTEXTURE3DPROC)getProcAddress("glFramebufferTexture3D", "glFramebufferTexture3DEXT", "glFramebufferTexture3DARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glFramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)getProcAddress("glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT", "glFramebufferRenderbufferARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        //glGetFramebufferAttachmentParameteriv = (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)getProcAddress("glGetFramebufferAttachmentParameteriv", "glGetFramebufferAttachmentParameterivEXT", "glGetFramebufferAttachmentParameterivARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glGenerateMipmap = (PFNGLGENERATEMIPMAPPROC)getProcAddress("glGenerateMipmap", "glGenerateMipmapEXT", "glGenerateMipmapARB"); // EXT_framebuffer_object or ARB_framebuffer_object
        glDrawBuffers = (PFNGLDRAWBUFFERSPROC)getProcAddress("glDrawBuffers", "glDrawBuffersEXT", "glDrawBuffersARB"); // EXT_framebuffer_object or ARB_framebuffer_object

#ifdef USE_DEPTH
        typedef void (APIENTRYP PFNGLGENRENDERBUFFERSPROC)(GLsizei n, GLuint* renderbuffers);
        typedef void (APIENTRYP PFNGLBINDRENDERBUFFERPROC)(GLenum target, GLuint renderbuffer);
        typedef void (APIENTRYP PFNGLRENDERBUFFERSTORAGEPROC)(GLenum target, GLenum internalformat, GLsizei width, GLsizei height);
        typedef void (APIENTRYP PFNGLDELETERENDERBUFFERSPROC)(GLsizei n, const GLuint* renderbuffers);
        glGenRenderbuffers= (PFNGLGENRENDERBUFFERSPROC)getProcAddress("glGenRenderbuffers", "glGenRenderbuffersEXT", "glGenRenderbuffersARB");
        glBindRenderbuffer = (PFNGLBINDRENDERBUFFERPROC)getProcAddress("glBindRenderbuffer", "glBindRenderbufferEXT", "glBindRenderbufferARB");
        glRenderbufferStorage = (PFNGLRENDERBUFFERSTORAGEPROC)getProcAddress("glRenderbufferStorage", "glRenderbufferStorageEXT", "glRenderbufferStorageARB");
        glDeleteRenderbuffers = (PFNGLDELETERENDERBUFFERSPROC)getProcAddress("glDeleteRenderbuffers", "glDeleteRenderbuffersEXT", "glDeleteRenderbuffersARB");
#endif

        // GL_VERSION_3_2 or GL_ARB_sync or GL_EXT_sync
        // Sync Objects https://www.opengl.org/wiki/Sync_Object
        //glFenceSync = (PFNGLFENCESYNCPROC)getProcAddress("glFenceSync​", "glFenceSync​EXT", "glFenceSync​ARB");
        //glIsSync = (PFNGLISSYNCPROC)getProcAddress("glIsSync", "glIsSyncEXT", "glIsSyncARB");
        //glDeleteSync = (PFNGLDELETESYNCPROC)getProcAddress("glDeleteSync", "glDeleteSyncEXT", "glDeleteSyncARB");
        //glClientWaitSync = (PFNGLCLIENTWAITSYNCPROC)getProcAddress("glClientWaitSync​", "glClientWaitSync​EXT", "glClientWaitSync​ARB");
        //glWaitSync = (PFNGLWAITSYNCPROC)getProcAddress("glWaitSync​", "glWaitSync​EXT", "glWaitSync​ARB");
    }
#endif // if !defined(USE_OSMESA) && ( defined(_WIN32) || defined(__WIN32__) || defined(WIN32 ) )

#ifdef USE_OPENGL
    if (createContextData) {
        return contextData;
    }
#endif

    return NULL;
} // ShadertoyPlugin::contextAttached

/*
 * Action called when an effect is about to be detached from an
 * OpenGL context
 *
 * The purpose of this action is to allow a plugin to deallocate any resource
 * allocated in \ref ::kOfxActionOpenGLContextAttached just before the host
 * decouples a plugin from an OpenGL context.
 * The host must call this with the same OpenGL context active as it
 * called with the corresponding ::kOfxActionOpenGLContextAttached.
 */
void
ShadertoyPlugin::contextDetached(void* contextData)
{
    // Shadertoy:
#ifdef USE_OPENGL
    // The spec says the host calls this with the same OpenGL context active as in
    // kOfxActionOpenGLContextAttached, so this is where the GL program can be deleted
    // (deleting the ShadertoyShader alone leaked the program on each detach).
    if (contextData) {
        deleteShaderProgram( (ShadertoyShader*)( (OpenGLContextData*)contextData )->imageShader );
        delete (ShadertoyShader*)( (OpenGLContextData*)contextData )->imageShader;
        ( (OpenGLContextData*)contextData )->imageShader = NULL;
        delete (OpenGLContextData*)contextData;
    } else {
        // the single context data is kept, but its program belongs to the detached context
        ShadertoyShader* const shader = (ShadertoyShader*)_openGLContextData.imageShader;
        deleteShaderProgram(shader);
#     ifdef SHADERTOY_CORE_CONTEXT
        shader->releaseCoreContext();
#     endif
        _openGLContextAttached = false;
    }
#else
    assert(!contextData); // context data is handled differently in CPU rendering
#endif
}

#ifdef USE_OSMESA
bool
ShadertoyPlugin::OSMesaDriverSelectable()
{
#ifdef OSMESA_GALLIUM_DRIVER

    return true;
#else

    return false;
#endif
}

#endif // USE_OSMESA

} // namespace Shadertoy

