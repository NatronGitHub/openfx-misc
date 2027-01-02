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
#include <chrono>
#include <cmath>
#include <algorithm>
#include <iterator>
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

#ifdef USE_OSMESA
#  define GL_GLEXT_PROTOTYPES
#  include <GL/gl_mangle.h>
// no GL/glu_mangle.h: Shadertoy doesn't use GLU, and an OSMesa may have no GLU (e.g. the
// one of .github/tools/build-osmesa.sh, osmesa-install's BUILD_GLU=0)
#  include <GL/osmesa.h>
#  define RENDERFUNC renderMesa
#  define ShadertoyShader ShadertoyShaderMesa // in case OpenGL and Mesa use different type definitions
#else
#  define RENDERFUNC renderGL
#  define ShadertoyShader ShadertoyShaderOpenGL
#endif

#ifdef USE_OSMESA
#  include <GL/gl.h>
#  include <GL/glext.h>
#else
#  include "glad.h" // loaded by OFX::OGLContext
#  include "ofxsOGLRender.h"
#endif
#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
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

#define NBINPUTS SHADERTOY_NBINPUTS
#define NBUNIFORMS SHADERTOY_NBUNIFORMS
#define NBBUFFERS SHADERTOY_NBBUFFERS
#define NBTABS SHADERTOY_NBTABS

struct ShadertoyShader
{
    // The program of a tab
    struct Pass
    {
        Pass()
            : program(0)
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

    // What a channel of a tab reads
    struct InputImage
    {
        bool exists = false; // else it is black
        GLenum target = GL_TEXTURE_2D;
        GLuint texture = 0;
        OfxRectI bounds = {0, 0, 0, 0};
        bool hasMipmap = false; // made by the plug-in
    };

    // The images of the buffers. They are reused by the next buffers and frames: four 4K ones take a gigabyte, and a driver
    // may keep the memory of a deleted texture until much later.
    struct Buffers
    {
        struct Texture
        {
            GLuint texture;
            int width;
            int height;
            bool used;
        };

        std::vector<Texture> textures;
        // What a shader with feedback keeps for its next render: the last complete frame, and what it was computed from
        InputImage images[NBBUFFERS];
        std::vector<double> key; // what all the frames depend on
        std::vector<std::vector<double> > frames; // what each frame depends on, from Start Frame to the last one
        unsigned int sequence = 0; // ShadertoyPlugin::_sequence, if the frames depend on the inputs of the node
    };

#ifdef USE_OPENGL
    std::unique_ptr<OFX::OGLContext> context; // the one of this language, made by the first render
#endif
    ShadertoyPlugin::ShaderLanguageEnum language = ShadertoyPlugin::eShaderLanguageWebGL1; // the language of the last compilation
    std::string error; // the persistent message of the last compilation, if it failed
    Pass passes[NBTABS]; // by TabEnum
    Buffers buffers;
};

// A texture for the image of a buffer, of any value. The context of the buffers is current in these functions.
static
GLuint
acquireTexture(ShadertoyShader::Buffers& buffers,
               int width,
               int height)
{
    for (ShadertoyShader::Buffers::Texture& t : buffers.textures) {
        if ( !t.used && (t.width == width) && (t.height == height) ) {
            t.used = true;

            return t.texture;
        }
    }
    // the unused ones have the size of another render scale or bounding box
    for (std::size_t i = buffers.textures.size(); i-- > 0;) {
        if (!buffers.textures[i].used) {
            glDeleteTextures(1, &buffers.textures[i].texture);
            buffers.textures.erase(buffers.textures.begin() + i);
        }
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    buffers.textures.push_back({texture, width, height, true});
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F_ARB, width, height, 0, GL_RGBA, GL_FLOAT, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);

    return texture;
}

static
void
recycleTexture(ShadertoyShader::Buffers& buffers,
               GLuint texture)
{
    for (ShadertoyShader::Buffers::Texture& t : buffers.textures) {
        if (t.texture == texture) {
            t.used = false;
        }
    }
}

static
void
releaseBuffers(ShadertoyShader::Buffers& buffers)
{
    for (const ShadertoyShader::Buffers::Texture& t : buffers.textures) {
        glDeleteTextures(1, &t.texture);
    }
    buffers = ShadertoyShader::Buffers();
}

// Delete the GL programs and the buffers of a shader, in the context that owns them, which is current.
static
void
deletePasses(ShadertoyShader* shader)
{
    for (ShadertoyShader::Pass& pass : shader->passes) {
        glDeleteProgram(pass.program); // (0 is ignored)
        pass.program = 0;
    }
    releaseBuffers(shader->buffers);
}

// The same, from any context: deleting the ShadertoyShader alone would leak them.
static
void
deleteShaderPrograms(ShadertoyShader* shader)
{
    if (!shader) {
        return;
    }
#ifdef USE_OPENGL
    if (!shader->context) {
        return; // no program yet
    }
    const OFX::OGLRender render(*shader->context);
    if (!render) {
        for (ShadertoyShader::Pass& pass : shader->passes) {
            pass.program = 0; // the host has deleted its context, or will
        }
        shader->buffers = ShadertoyShader::Buffers();

        return;
    }
#endif
    deletePasses(shader);
}

// The largest anisotropy of the current context, whose extensions are these, or 0.
static
float
getMaxAnisotropy(const std::string& extensions)
{
    GLfloat value = 0.f;
    if ( (' ' + extensions + ' ').find(" GL_EXT_texture_filter_anisotropic ") != std::string::npos ) {
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &value);
    }

    return value;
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
            // the program belongs to this context, which is about to be destroyed
            deleteShaderPrograms( (ShadertoyShader*)_openGLContextData.imageShader );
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
                // the program belongs to this context, which is about to be destroyed:
                // delete it, and do not delete its stale name in the new context
                deleteShaderPrograms( (ShadertoyShader*)_openGLContextData.imageShader );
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
            OpenGLContextData* contextData = &_openGLContextData;
            // force recompiling the shader
            contextData->imageShaderID = 0;
            contextData->imageShaderUniformsID = 0;
            contextData->maxAnisoMax = getMaxAnisotropy( (const char*)glGetString(GL_EXTENSIONS) );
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

// The fragment shader of a tab: the header of its language, the samplers, the source of Common, that of the tab (the lines
// of both keep their numbers in the compiler's messages, see nameLogTabs()), and main() if the header does not have it.
static std::string
fragmentShaderSource(std::string source,
                     std::string common,
                     ShadertoyPlugin::ShaderLanguageEnum language)
{
    for (std::string* str : {&source, &common}) {
        removeLineStartingWith(*str, "const vec2 iRenderScale");
        removeLineStartingWith(*str, "const vec2 iChannelOffset");
    }
    const bool isWebGL2 = (language == ShadertoyPlugin::eShaderLanguageWebGL2);
    std::string fsSource = isWebGL2 ? fsHeaderWebGL2 : fsHeader;
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        fsSource += std::string("uniform sampler2D iChannel") + (char)('0' + i) + ";\n";
    }
    // the number of the #line directive is that of the next line since GLSL 3.30, of its own line before
    const std::string line = isWebGL2 ? "#line 1" : "#line 0";
    if ( !isBlank(common) ) {
        fsSource += line + " 1\n" + common + '\n';
    }
    fsSource += line + " 0\n" + source + '\n';
    if (!isWebGL2) {
        fsSource += fsFooter;
    }

    return fsSource;
}

// Compile and link the fragment shader into pass.program, and get the locations of the
// builtin uniforms. Returns false, with the compiler log in errstr, if it fails.
static bool
compileProgram(ShadertoyShader::Pass& pass,
               ShadertoyPlugin::ShaderLanguageEnum language,
               const char* fragmentShader,
               std::string& errstr)
{
    const std::string& vertexShader = (language == ShadertoyPlugin::eShaderLanguageWebGL2) ? vsSourceWebGL2 : vsSource;
    const GLuint program = compileAndLinkProgram(vertexShader.c_str(), fragmentShader, errstr);
    pass.program = program;
    if (program == 0) {
        return false;
    }
    pass.iResolutionLoc        = glGetUniformLocation(program, "iResolution");
    pass.iTimeLoc        = glGetUniformLocation(program, "iTime");
    if (pass.iTimeLoc == -1) {
        // for backward compatibility with older (pre-0.9.3) shaders
        pass.iTimeLoc        = glGetUniformLocation(program, "iGlobalTime");
    }
    pass.iTimeDeltaLoc         = glGetUniformLocation(program, "iTimeDelta");
    pass.iFrameRateLoc         = glGetUniformLocation(program, "iFrameRate");
    pass.iFrameLoc             = glGetUniformLocation(program, "iFrame");
    pass.iChannelTimeLoc       = glGetUniformLocation(program, "iChannelTime");
    pass.iMouseLoc             = glGetUniformLocation(program, "iMouse");
    pass.iDateLoc              = glGetUniformLocation(program, "iDate");
    pass.iSampleRateLoc        = glGetUniformLocation(program, "iSampleRate");
    pass.iChannelResolutionLoc = glGetUniformLocation(program, "iChannelResolution");
    pass.ifFragCoordOffsetUniformLoc = glGetUniformLocation(program, "ifFragCoordOffsetUniform");
    pass.iRenderScaleLoc = glGetUniformLocation(program, "iRenderScale");
    pass.iChannelOffsetLoc = glGetUniformLocation(program, "iChannelOffset");
    char iChannelX[10] = "iChannelX"; // index 8 holds the channel character
    assert(NBINPUTS < 10 && iChannelX[8] == 'X');
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        iChannelX[8] = '0' + (char)i;
        pass.iChannelLoc[i] = glGetUniformLocation(pass.program, iChannelX);
        //printf("%s -> %d\n", iChannelX, (int)pass.iChannelLoc[i]);
    }

    return true;
}

// Add what the uniforms of the program of a tab tell to params: whether it uses iMouse, and the extra parameters, except
// those of the tabs before it. source is the code of Common and of the tab.
static void
listShaderParams(GLuint program,
                 const char* source,
                 bool isWebGL2,
                 ShadertoyPlugin::ImageShaderParams& params)
{
    std::vector<ShadertoyPlugin::ExtraParameter> extraParameters;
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
        for (i = 0; i < count; i++) {
            name.resize((unsigned)bufSize);
            glGetActiveUniform(program, (GLuint)i, bufSize, &length, &size, &type, &name[0]);
            glCheckError();
            name.resize((unsigned)length);
            //DPRINT( ("Uniform #%d Type: %s Name: %s\n", i, glGetEnumString(type), (const char*)&name[0]) );
            GLint loc = glGetUniformLocation(program, &name[0]);

            if (loc >= 0) {
                // mark if shader has mouse params
                if (name == "iMouse") {
                    params.hasMouse = true;
                    continue;
                }

                if ( ( (name.size() == 9) && starts_with(name, "iChannel") && (name[8] >= '0') && (name[8] < '0' + NBINPUTS) ) ||
                     (name == "iResolution") ||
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
                getExtraParameterInfo(source, p);

                const bool isKnown = std::any_of(params.extraParameters.begin(), params.extraParameters.end(), [&](const ShadertoyPlugin::ExtraParameter& other) { return other.getName() == name; });
                if (!isKnown) {
                    extraParameters.push_back(p);
                }
            } // if (loc >= 0)
        } // for (i = 0; i < count; i++) {
    }

    std::sort(extraParameters.begin(), extraParameters.end(), ShadertoyPlugin::ExtraParameter::less_than_pos());
    params.extraParameters.insert( params.extraParameters.end(), extraParameters.begin(), extraParameters.end() );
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

#ifdef USE_OPENGL
// The image of an input as a texture of the host, or NULL if there is none at this time: "the plug-in should continue
// operation, but assume the image was black and transparent" (clipLoadTexture, ofxGPURender.h)
static OFX::Texture*
loadInputTexture(OFX::Clip& clip,
                 double time)
{
    try {
        return clip.loadTexture(time);
    } catch (const OFX::Exception::Suite& e) {
        if (e.status() == kOfxStatFailed) {
            return NULL;
        }
        throw;
    }
}

#endif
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
rendererInfo(const std::string& extensions)
{
    const auto info = [](GLenum name) {
                          const char* value = (const char*)glGetString(name);

                          return std::string(value ? value : "N/A");
                      };
    int major, minor;
    getGlVersion(&major, &minor);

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

    GLuint newFramebuffer()
    {
        GLuint framebuffer = 0;
        glGenFramebuffers(1, &framebuffer);
        _framebuffers.push_back(framebuffer);

        return framebuffer;
    }

#ifdef USE_OPENGL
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
        if ( !_framebuffers.empty() ) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers( (GLsizei)_framebuffers.size(), _framebuffers.data() );
            _framebuffers.clear();
        }
#ifdef USE_OPENGL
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
    std::vector<GLuint> _framebuffers;
#ifdef USE_OPENGL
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

    bool inputConnected[NBINPUTS];
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        inputConnected[i] = inputEnable[i] && _srcClips[i] && _srcClips[i]->isConnected();
    }
    OFX::auto_ptr<const OFX::ImageBase> src[NBINPUTS];
    const OFX::Image* srcImage[NBINPUTS];
    const OFX::Texture* srcTexture[NBINPUTS];
#ifdef USE_OPENGL

    if (args.openGLEnabled) {
        // (OpenGL direct rendering only)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            srcTexture[i] = ( inputConnected[i] ?
                             loadInputTexture(*_srcClips[i], time) : 0 );
            src[i].reset(srcTexture[i]);
            srcImage[i] = NULL;
        }
    } else
#endif
    {
        // (OpenGL off-screen rendering or OSMesa)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            srcImage[i] = ( inputConnected[i] ?
                           _srcClips[i]->fetchImage(time) : 0 );
            src[i].reset(srcImage[i]);
            srcTexture[i] = NULL;
        }
    }

    std::vector<OFX::BitDepthEnum> srcBitDepth(NBINPUTS, OFX::eBitDepthNone);
    std::vector<OFX::PixelComponentEnum> srcComponents(NBINPUTS, OFX::ePixelComponentNone);
    std::vector<GLenum> srcTarget(NBINPUTS, GL_TEXTURE_2D);
    std::vector<GLuint> srcIndex(NBINPUTS);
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
    // The renders of a shader with feedback run one at a time, in the same context, the last of the list. This is only for
    // speed: a render goes on from the frame that the context kept if its own is the same or a later one, else it computes
    // all the frames from Start Frame again. The earliest frame that waits is thus the next one. (Renders of several sizes
    // at once still replace each other's buffers. _feedback may not be up to date: the image is the same.)
    RenderTurn feedbackTurn(_feedbackQueue);
    if ( (_feedback & kFeedback) && !feedbackTurn.wait( time, [this]() { return abort(); } ) ) {
        return;
    }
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
    const auto makeCurrent = [&]() {
                                 osmesa->setContext(GL_RGBA, depthBits, type, stencilBits, accumBits, cpuDriver, buffer, w, h, bufferRowLength, bufferYUp);
                             };
    makeCurrent();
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
    }
    std::unique_lock<std::timed_mutex> contextDataLock(_openGLContextDataMutex, std::defer_lock);
    if (!args.openGLContextData) {
        // (released before the calls that may wait for the host's main thread, CP.22)
        while ( !contextDataLock.try_lock_for( std::chrono::milliseconds(20) ) ) {
            if ( abort() ) {
                return; // (the other render may compute many frames)
            }
        }
    }
#endif
#ifdef USE_OSMESA
    OpenGLContextData* contextData = &osmesa->_openGLContextData;
#endif
    ShadertoyShader* const shadertoy = (ShadertoyShader *)contextData->imageShader;
    assert(shadertoy);
    const bool isWebGL2 = (_shaderLanguage->getValue() == eShaderLanguageWebGL2);
    const ShaderLanguageEnum language = isWebGL2 ? eShaderLanguageWebGL2 : eShaderLanguageWebGL1;

#ifdef USE_OPENGL
    const std::string languageName = isWebGL2 ? "Shader Language WebGL 2: " : "Shader Language WebGL 1: ";
    if (shadertoy->context && !args.openGLContextData && !shadertoy->context->isCurrent()) {
        // the host may render in several contexts without telling which
        deleteShaderPrograms(shadertoy);
        shadertoy->context.reset();
    }
    const bool newContext = !shadertoy->context || (language != shadertoy->language);
    if (newContext) {
        std::string error;
        deleteShaderPrograms(shadertoy);
        shadertoy->context.reset(); // give back its GPU memory first
        shadertoy->context = createOpenGLContext(language, error);
        if (!shadertoy->context) {
            contextDataLock = std::unique_lock<std::timed_mutex>();
            setPersistentMessage(OFX::Message::eMessageError, "", languageName + error);
            OFX::throwSuiteStatusException(kOfxStatFailed);
        }
    }
#else
    const bool newContext = false; // (see OSMesaPrivate::setContext())
#endif

    // What the render needs from the host: read here, since its functions expect its own context and state
    unsigned int imageShaderID;
    unsigned int imageShaderUniformsID;
    bool updateParams;
    {
        std::lock_guard<std::mutex> lock(_imageShaderMutex);
        imageShaderID = _imageShaderID;
        imageShaderUniformsID = _imageShaderUniformsID;
        // (only once: in a host that sets no param in a render, updateExtra() waits for the user)
        updateParams = _imageShaderUpdateParams && !_imageShaderCompiled;
    }
    // (also if a parameter has another name or type: in the same program, its old uniform would keep its last value)
    const bool mustRecompile = newContext || (imageShaderID != contextData->imageShaderID) || (language != shadertoy->language) || updateParams ||
                               (imageShaderUniformsID != contextData->imageShaderUniformsID);
    // (the source is read after its ID: if it changes now, the next render compiles it again)
    ShaderSources sources;
    BBoxEnum bbox = eBBoxDefault;
    if (mustRecompile) {
        getSources(sources);
        bbox = (BBoxEnum)_bbox->getValueAtTime(time);
    }
    // what each channel of each tab reads, its filter (nearest = GL_NEAREST/GL_NEAREST, linear = GL_LINEAR/GL_LINEAR,
    // mipmap = GL_LINEAR_MIPMAP_LINEAR/GL_LINEAR) and its wrap mode (clamp = GL_CLAMP_TO_EDGE)
    TabChannel channels[NBTABS][NBINPUTS];
    for (int tab = 0; tab < NBTABS; ++tab) {
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            TabChannel& channel = channels[tab][i];
            channel.input = (std::max)( 0, (std::min)(_channelInput[tab][i]->getValue(), NBINPUTS + NBBUFFERS - 1) );
            channel.filter = (FilterEnum)_channelFilter[tab][i]->getValueAtTime(time);
            channel.wrap = (WrapEnum)_channelWrap[tab][i]->getValueAtTime(time);
        }
    }
    double fps = _dstClip->getFrameRate();
    if (fps <= 0) {
        fps = 1.;
    }
    const OfxPointD& rs = args.renderScale;
    struct ParamValue
    {
        int i = 0; // bool, int
        double f[4] = {0., 0., 0., 0.}; // float, vec2, vec3, vec4
    };
    const unsigned paramCount = (unsigned)(std::max)( 0, (std::min)(_paramCount->getValue(), (int)_paramType.size()) );
    std::vector<UniformTypeEnum> paramTypes(paramCount);
    std::vector<std::string> paramNames(paramCount);
    for (unsigned i = 0; i < paramCount; ++i) {
        if (mustRecompile) {
            _paramName[i]->getValue(paramNames[i]);
        }
        paramTypes[i] = (UniformTypeEnum)_paramType[i]->getValue();
    }
    // What a frame reads from the host, besides the images
    struct FrameValues
    {
        double time = 0.;
        OfxRectI bounds = {0, 0, 0, 0}; // of the whole output
        GLfloat mouse[4] = {0.f, 0.f, 0.f, 0.f};
        GLfloat date[4] = {0.f, 0.f, 0.f, 0.f};
        std::vector<ParamValue> params;
    };
    struct FrameUses
    {
        bool mouse = true;
        bool date = true;
        std::vector<bool> params;
    };
    const auto readFrame = [&](double frameTime, const FrameUses& uses) {
        FrameValues frame;
        frame.time = frameTime;
        OFX::Coords::toPixelEnclosing(_dstClip->getRegionOfDefinition(frameTime), rs, _dstClip->getPixelAspectRatio(), &frame.bounds);
        if (uses.mouse) {
            // mouse parameters, see:
            // https://www.shadertoy.com/view/Mss3zH
            // https://www.shadertoy.com/view/4sf3RN
            // https://www.shadertoy.com/view/XsGSDz

            double x, y, xc, yc;
            if ( !_mouseParams->getValueAtTime(frameTime) ) {
                x = y = xc = yc = 0.;
            } else {
                _mousePosition->getValueAtTime(frameTime, x, y);
                _mouseClick->getValueAtTime(frameTime, xc, yc);
                if ( !_mousePressed->getValueAtTime(frameTime) ) {
                    // negative is mouse released
                    // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderCanvasViewController.m#L315
                    xc = -xc;
                    yc = -yc;
                }
            }
            frame.mouse[0] = (GLfloat)(x * rs.x);
            frame.mouse[1] = (GLfloat)(y * rs.y);
            frame.mouse[2] = (GLfloat)(xc * rs.x);
            frame.mouse[3] = (GLfloat)(yc * rs.y);
        }
        if (uses.date) {
            // https://www.shadertoy.com/view/4sf3RN
            // month starts at 0
            // day starts at 1
            // time in seconds is from 0 to 86400 (24*60*60)
            // do not use the current date, as it may generate a different image at each render
            double year, month, day, seconds;
            _date->getValueAtTime(frameTime, year, month, day, seconds);
            year = std::floor(year);
            month = std::floor(month);
            day = std::floor(day);
            seconds += (GLfloat)(frameTime / fps);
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
            frame.date[0] = (GLfloat)year;
            frame.date[1] = (GLfloat)month;
            frame.date[2] = (GLfloat)day;
            frame.date[3] = (GLfloat)seconds;
        }
        frame.params.resize(paramCount);
        for (unsigned i = 0; i < paramCount; ++i) {
            if (!uses.params[i]) {
                continue;
            }
            ParamValue& p = frame.params[i];
            switch (paramTypes[i]) {
            case eUniformTypeNone:
                break;
            case eUniformTypeBool:
                p.i = _paramValueBool[i]->getValueAtTime(frameTime);
                break;
            case eUniformTypeInt:
                p.i = _paramValueInt[i]->getValueAtTime(frameTime);
                break;
            case eUniformTypeFloat:
                p.f[0] = _paramValueFloat[i]->getValueAtTime(frameTime);
                break;
            case eUniformTypeVec2:
                _paramValueVec2[i]->getValueAtTime(frameTime, p.f[0], p.f[1]);
                break;
            case eUniformTypeVec3:
                _paramValueVec3[i]->getValueAtTime(frameTime, p.f[0], p.f[1], p.f[2]);
                break;
            case eUniformTypeVec4:
                _paramValueVec4[i]->getValueAtTime(frameTime, p.f[0], p.f[1], p.f[2], p.f[3]);
                break;
            }
        }

        return frame;
    };
    FrameUses allUses;
    allUses.params.assign(paramCount, true);
    const FrameValues frame = readFrame(time, allUses); // of this render

    bool aborted = abort();
    const bool offScreen = !args.openGLEnabled;
    bool needsInfo;
    {
        std::lock_guard<std::mutex> lock(_rendererInfoMutex);
        needsInfo = _rendererInfo.empty();
    }
#ifdef USE_OPENGL
    std::optional<OFX::OGLRender> render; // the context is the one of the language, not the host's, until it is reset
#endif
    RenderObjects objects; // (destroyed before render)
    // The next render that succeeds clears this message
    const auto failWithMessage = [&](const std::string& message) {
                                     objects.release();
#ifdef USE_OPENGL
                                     render.reset(); // the host's context and state are needed to call its functions
                                     contextDataLock = std::unique_lock<std::timed_mutex>();
#endif
                                     _renderFailed = true;
                                     setPersistentMessage(OFX::Message::eMessageError, "", message);
                                     OFX::throwSuiteStatusException(kOfxStatFailed);
                                 };
#ifdef USE_OPENGL
    const auto failRender = [&]() {
                                failWithMessage( languageName + "the OpenGL render failed: " + render->error() );
                            };
    if (mustRecompile || needsInfo) {
        render.emplace(*shadertoy->context);
        if (!*render) {
            failRender();
        }
        if (newContext) {
            contextData->maxAnisoMax = getMaxAnisotropy( shadertoy->context->extensions() );
        }
    }
#endif
    if (needsInfo) {
#ifdef USE_OPENGL
        const std::string info = rendererInfo( shadertoy->context->extensions() );
#else
        const std::string info = rendererInfo( (const char*)glGetString(GL_EXTENSIONS) );
#endif
        std::lock_guard<std::mutex> lock(_rendererInfoMutex);
        _rendererInfo = info;
    }

    // compile and link the shader if necessary
    bool imageShaderParamsUpdated = false;
    // The messages of a failed compilation are posted after the lock is released: sendMessage()
    // may wait for the host's main thread, which may be waiting for this lock in changedParam()
    // (C++ Core Guidelines CP.22: never call unknown code while holding a lock).
    std::string compileError; // set on failure; "" if there is no compiler log to show
    std::string compileMessage; // the persistent message
    bool compileFailed = false;
    TabGraph graph;
    do {
        std::lock_guard<std::mutex> lock(_imageShaderMutex);
        contextData->imageShaderID = imageShaderID;
        contextData->imageShaderUniformsID = imageShaderUniformsID;

        if (!mustRecompile && !shadertoy->passes[eTabImage].program) {
            // The last compilation of this shader failed on this context, and imageShaderID
            // was already updated, so it will not be recompiled: fail instead of rendering
            // with an invalid program (which would produce garbage that may be cached).
            compileFailed = true;
            compileMessage = shadertoy->error;
            break;
        }
        if (mustRecompile) {
            deletePasses(shadertoy);
            shadertoy->language = language;
            shadertoy->error.clear();
#ifdef USE_OSMESA
            int major, minor;
            getGlVersion(&major, &minor);
            if ( isWebGL2 && (major * 10 + minor < 33) ) {
                compileFailed = true;
                shadertoy->error = compileMessage = "Shader Language WebGL 2 needs OpenGL 3.3 or later, and this is OpenGL " +
                                                    unsignedToString( (unsigned int)major ) + '.' + unsignedToString( (unsigned int)minor );
                break;
            }
#endif
            // every tab that has a source, also one that Image does not use
            bool hasTabs = !isBlank(sources[eTabCommon]);
            for (int tab = 0; tab < NBBUFFERS; ++tab) {
                hasTabs = hasTabs || !isBlank(sources[tab]);
            }
            for (int tab = 0; tab < NBTABS && !compileFailed; ++tab) {
                if ( (tab != eTabImage) && isBlank(sources[tab]) ) {
                    continue;
                }
                const std::string fsSource = fragmentShaderSource(sources[tab], sources[eTabCommon], language);
                std::string errstr;
                if ( !compileProgram(shadertoy->passes[tab], language, fsSource.c_str(), errstr) ) {
                    compileFailed = true;
                    std::string hint = getTabsHint(sources[tab]);
                    if ( hint.empty() ) {
                        hint = getLanguageHint(sources[eTabCommon] + '\n' + sources[tab], errstr, language);
                    }
                    compileMessage = (hasTabs ? std::string(tabName(tab)) + ": " : std::string()) + "Failed to compile and link program";
                    if ( !hint.empty() ) {
                        compileMessage += ": " + hint;
                    }
                    shadertoy->error = compileMessage;
                    compileError = ( hint.empty() ? std::string() : (hint + "\n\n") ) + (hasTabs ? nameLogTabs(errstr, tab) : errstr);
                }
            }
            if (compileFailed) {
                deletePasses(shadertoy);
                break;
            }
            for (ShadertoyShader::Pass& pass : shadertoy->passes) {
                std::fill(pass.iParamLoc, pass.iParamLoc + NBUNIFORMS, -1);
                for (unsigned i = 0; pass.program && i < paramCount; ++i) {
                    if ( !paramNames[i].empty() ) {
                        pass.iParamLoc[i] = glGetUniformLocation( pass.program, paramNames[i].c_str() );
                    }
                }
            }
        }
        // the tabs to render: Image, and the buffers that they read
        int reads[NBTABS][NBINPUTS];
        for (int tab = 0; tab < NBTABS; ++tab) {
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                const int buffer = channels[tab][i].input - NBINPUTS;
                const bool isRead = (shadertoy->passes[tab].iChannelLoc[i] >= 0) && ( (buffer < 0) || shadertoy->passes[buffer].program );
                reads[tab][i] = isRead ? channels[tab][i].input : -1;
            }
        }
        graph = getTabGraph(reads);
        if (mustRecompile) {
            // (if the source was compiled again meanwhile, the next render does this)
            const bool isLatest = (imageShaderID == _imageShaderID);
            if (updateParams && isLatest && _imageShaderUpdateParams) { // (updateExtra() may have reset it meanwhile)
                ImageShaderParams params;
                params.bbox = bbox; // (the source may override it)
                getBboxInfo( (sources[eTabImage] + '\n' + sources[eTabCommon]).c_str(), params.bbox );
                for (int tab = 0; tab < NBTABS; ++tab) {
                    if (graph.used[tab]) {
                        listShaderParams(shadertoy->passes[tab].program, (sources[eTabCommon] + '\n' + sources[tab]).c_str(), isWebGL2, params);
                    }
                }
                // the inputs of the node: their labels are those of Image, else of the first buffer that gives one
                for (int n = 0; n < NBTABS; ++n) {
                    const int tab = (n == 0) ? (int)eTabImage : n - 1;
                    for (unsigned i = 0; graph.used[tab] && i < NBINPUTS; ++i) {
                        if (shadertoy->passes[tab].iChannelLoc[i] < 0) {
                            continue;
                        }
                        const TabChannel channel = getTabChannel(sources, tab, i);
                        const int input = channels[tab][i].input;
                        if (input < NBINPUTS) {
                            params.inputEnabled[input] = true;
                            if ( params.inputLabel[input].empty() ) {
                                params.inputLabel[input] = channel.label;
                                params.inputHint[input] = channel.hint;
                            }
                        }
                    }
                }
                _imageShaderParams = params;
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
    } while (false);
#ifdef USE_OPENGL
    render.reset(); // the host's functions are called, and the inputs of the render below depend on the program
#endif
    if (compileFailed) {
#ifdef USE_OPENGL
        contextDataLock = std::unique_lock<std::timed_mutex>();
#endif
        setPersistentMessage(OFX::Message::eMessageError, "", compileMessage);
        if ( !compileError.empty() ) {
            sendMessage( OFX::Message::eMessageError, "", compileError.c_str() );
        }
        OFX::throwSuiteStatusException(kOfxStatFailed);
    }

    const float maxAniso = contextData->maxAnisoMax; // 0 if there is none
    GLuint bufferFramebuffer = 0;
    const bool usesBuffers = std::any_of(graph.used, graph.used + NBBUFFERS, [](bool used) { return used; });
    const int firstFrame = graph.hasFeedback ? _startFrame->getValue() : 0; // of iFrame and iTime
    bool keepsBuffer[NBBUFFERS] = {}; // for the next frame, or to render Image again
    for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
        keepsBuffer[buffer] = graph.hasFeedback && graph.used[buffer] && (graph.readsPrevious[buffer] || graph.lastReader[buffer] == eTabImage);
    }

    // Load an input of the node into a texture (OpenGL off-screen rendering or OSMesa)
    const auto loadInput = [&](GLenum target, const OFX::Image& image) {
        const GLuint texture = objects.newTexture();
        const bool isAlpha = (image.getPixelComponents() == OFX::ePixelComponentAlpha);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(target, texture);
        if (isWebGL2 && isAlpha) {
            // no alpha-only textures in a core-profile context: a red one, read as an alpha-only one
            const GLint swizzle[] = {GL_ZERO, GL_ZERO, GL_ZERO, GL_RED};
            glTexParameteriv(target, GL_TEXTURE_SWIZZLE_RGBA, swizzle);
            loadTexture(target, (type == GL_FLOAT) ? GL_R32F : (type == GL_UNSIGNED_SHORT) ? GL_R16 : GL_R8, GL_RED, type, image);
        } else {
            const GLenum components = isAlpha ? GL_ALPHA : GL_RGBA;
            loadTexture(target, textureInternalFormat(components, type), components, type, image);
        }
        glBindTexture(target, 0);

        return texture;
    };

    const auto hostAborts = [&]() {
#ifdef USE_OPENGL
                                return false; // (the host is not called during a render)
#else

                                return abort();
#endif
                            };
    // Render a tab of a frame, in the OGLRender and the framebuffer of the caller. For a buffer, its image in images, which
    // has the inputs of the node and the buffers by the number of TabChannel::input, becomes the new one.
    const auto renderTab = [&](int tab, const FrameValues& frame, ShadertoyShader::InputImage* images) {
        const ShadertoyShader::Pass& pass = shadertoy->passes[tab];
        const bool isBuffer = (tab != eTabImage);
        const int fullWidth = frame.bounds.x2 - frame.bounds.x1;
        const int fullHeight = frame.bounds.y2 - frame.bounds.y1;
        const GLfloat t = (GLfloat)( (frame.time - firstFrame) / fps );
        ShadertoyShader::InputImage image; // of the buffer: the tab may read its previous one
        // the size of what is drawn: a buffer is rendered whole, since the next tabs may read any pixel
        const int width = isBuffer ? fullWidth : w;
        const int height = isBuffer ? fullHeight : h;
        if (isBuffer) {
            image.exists = true;
            image.bounds = frame.bounds;
            image.texture = acquireTexture(shadertoy->buffers, width, height);
            glBindFramebuffer(GL_FRAMEBUFFER, bufferFramebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, image.target, image.texture, 0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                releaseBuffers(shadertoy->buffers);
                failWithMessage( std::string(tabName(tab)) + ": an image of " +
                                 unsignedToString( (unsigned int)width ) + 'x' + unsignedToString( (unsigned int)height ) +
                                 " can't be rendered (it is too large, or there is not enough memory)" );
            }
            glViewport(0, 0, width, height);
        } else if (bufferFramebuffer) {
#ifdef USE_OPENGL
            render->bindOutput();
#else
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, w, h);
#endif
        }

        if (!isWebGL2) {
            // setup the projection
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glOrtho(0, width, 0, height, -1, 1);
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
        }
        glClear(GL_DEPTH_BUFFER_BIT); // does not hurt, even if there is no Z-buffer (Sony Catalyst)
#ifdef USE_OPENGL
        const bool mustClear = isBuffer; // (OGLRender clears the output)
#else
        const bool mustClear = true;
#endif
        if (mustClear) {
            // for the pixels that the shader discards: the image has any value, or that of another buffer
            glClearColor(0.f, 0.f, 0.f, 0.f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glCheckError();

        glUseProgram(pass.program);
        glCheckError();

        // Uniform locations may be -1 if the Uniform was optimised out by the compîler.
        // see https://www.opengl.org/wiki/GLSL_:_common_mistakes#glGetUniformLocation_and_glGetActiveUniform
        if (pass.iResolutionLoc >= 0) {
            // last coord is 1.
            // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderPassRenderer.m#L329
            glUniform3f (pass.iResolutionLoc, (GLfloat)fullWidth, (GLfloat)fullHeight, (GLfloat)1.f);
        }
        if (pass.iTimeLoc >= 0) {
            glUniform1f (pass.iTimeLoc, t);
        }
        if (pass.iTimeDeltaLoc >= 0) {
            glUniform1f (pass.iTimeDeltaLoc, (GLfloat)(1. / fps)); // is that it?
        }
        if (pass.iFrameRateLoc >= 0) {
            glUniform1f (pass.iFrameRateLoc, (GLfloat)fps);
        }
        if (pass.iFrameLoc >= 0) {
            // iFrame is an int: glUniform1f() is an error (GL_INVALID_OPERATION), which left it at 0
            glUniform1i (pass.iFrameLoc, (GLint)std::floor(frame.time - firstFrame));
        }
        if (pass.iChannelTimeLoc >= 0) {
            GLfloat tv[NBINPUTS];
            std::fill(tv, tv + NBINPUTS, t);
            glUniform1fv(pass.iChannelTimeLoc, NBINPUTS, tv);
        }
        if (pass.iChannelResolutionLoc >= 0) {
            GLfloat rv[3 * NBINPUTS];
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                const OfxRectI& bounds = images[channels[tab][i].input].bounds; // (empty without an image)
                rv[i * 3] = (GLfloat)(bounds.x2 - bounds.x1);
                rv[i * 3 + 1] = (GLfloat)(bounds.y2 - bounds.y1);
                // last coord is 1.
                // see https://github.com/beautypi/shadertoy-iOS-v2/blob/a852d8fd536e0606377a810635c5b654abbee623/shadertoy/ShaderPassRenderer.m#L329
                rv[i * 3 + 2] = 1;
            }
            glUniform3fv(pass.iChannelResolutionLoc, NBINPUTS, rv);
        }
        if (pass.iMouseLoc >= 0) {
            glUniform4fv(pass.iMouseLoc, 1, frame.mouse);
        }
        for (unsigned i = 0; i < paramCount; ++i) {
            const GLint location = pass.iParamLoc[i];
            if (location >= 0) {
                const ParamValue& p = frame.params[i];
                switch (paramTypes[i]) {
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
            ShadertoyShader::InputImage& image = images[channels[tab][i].input];
            const FilterEnum filter = channels[tab][i].filter;
            const WrapEnum wrap = channels[tab][i].wrap;
            const bool hasMipmap = (filter == eFilterMipmap) || (filter == eFilterAnisotropic);
            if (pass.iChannelLoc[i] < 0) {
                continue;
            }
            glActiveTexture(GL_TEXTURE0 + i);
            glUniform1i(pass.iChannelLoc[i], (GLint)i);
            // without an image, texture 0 is bound: the channel then reads black, not iChannel0
            GLenum target = image.exists ? image.target : 0;
#ifdef USE_OPENGL
            if ( !offScreen && (channels[tab][i].input < NBINPUTS) ) {
                target = render->bindInput( (unsigned)channels[tab][i].input ); // with its mipmaps
            } else
#endif
            {
                glBindTexture(target ? target : GL_TEXTURE_2D, target ? image.texture : 0);
                if (target && hasMipmap && !image.hasMipmap) {
                    image.hasMipmap = true;
                    glGenerateMipmap(target);
                }
            }
            if (target) {
                GLint min_filter = GL_NEAREST;
                GLint mag_filter = GL_NEAREST;
                switch (filter) {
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
                if (maxAniso > 0.f) {
                    glTexParameterf(target, GL_TEXTURE_MAX_ANISOTROPY_EXT, (filter == eFilterAnisotropic) ? maxAniso : 1.f);
                }
                glTexParameteri(target, GL_TEXTURE_MIN_FILTER, min_filter);
                glTexParameteri(target, GL_TEXTURE_MAG_FILTER, mag_filter);

                GLint wrapst = (wrap == eWrapClamp) ? GL_CLAMP_TO_EDGE : ( (wrap == eWrapMirror) ? GL_MIRRORED_REPEAT : GL_REPEAT );
                glTexParameteri(target, GL_TEXTURE_WRAP_S, wrapst);
                glTexParameteri(target, GL_TEXTURE_WRAP_T, wrapst);

                // The texture parameters vflip and srgb [default = false] should be handled by the reader
            }
        }
        glCheckError();
        if (pass.iDateLoc >= 0) {
            glUniform4fv(pass.iDateLoc, 1, frame.date);
        }
        if (pass.iSampleRateLoc >= 0) {
            glUniform1f(pass.iSampleRateLoc, 44100);
        }
        if (pass.ifFragCoordOffsetUniformLoc >= 0) {
            // a buffer is rendered whole
            // (gl_FragCoord starts at the corner of the viewport, which a host may have put anywhere)
            GLint viewport[4] = {0, 0, 0, 0};
            glGetIntegerv(GL_VIEWPORT, viewport);
            glUniform2f(pass.ifFragCoordOffsetUniformLoc, (GLfloat)( (isBuffer ? 0 : renderWindow.x1 - frame.bounds.x1) - viewport[0] ), (GLfloat)( (isBuffer ? 0 : renderWindow.y1 - frame.bounds.y1) - viewport[1] ));
            //DPRINT(("offset=%d,%d\n",(int)(renderWindow.x1 - frame.bounds.x1), (int)(renderWindow.y1 - frame.bounds.y1)));
        }
        if (pass.iRenderScaleLoc >= 0) {
            glUniform2f(pass.iRenderScaleLoc, (GLfloat)rs.x, (GLfloat)rs.y);
        }
        if (pass.iChannelOffsetLoc >= 0) {
            GLfloat rv[2 * NBINPUTS];
            rv[0] = (GLfloat)images[channels[tab][0].input].bounds.x1; // (0 without an image)
            rv[1] = (GLfloat)images[channels[tab][0].input].bounds.y1;
            for (unsigned i = 1; i < NBINPUTS; ++i) {
                const ShadertoyShader::InputImage& image = images[channels[tab][i].input];
                if (image.exists) {
                    rv[i * 2] = (GLfloat)image.bounds.x1 - rv[0];
                    rv[i * 2 + 1] = (GLfloat)image.bounds.y1 - rv[1];
                } else {
                    rv[i * 2] = rv[i * 2 + 1] = 0;
                }
            }
            glUniform2fv(pass.iChannelOffsetLoc, NBINPUTS, rv);
        }
        glCheckError();

#ifdef USE_OSMESA
        glPushAttrib(GL_ALL_ATTRIB_BITS); // (with OpenGL, OGLRender does it)
#else
        if ( !isBuffer && (dstComponents == OFX::ePixelComponentAlpha) ) {
            // The value of an Alpha image is in the alpha channel of its texture, which the host may give to another
            // effect as it is: the other channels stay 0. (OGLRender cleared them, and restores the mask)
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        }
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
        tile_w = width;
        tile_h = height;
#endif


        aborted = aborted || hostAborts();
        for (int y1 = 0; y1 < height && !aborted; y1 += tile_h) {
            for (int x1 = 0; x1 < width && !aborted; x1 += tile_w) {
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
                    glVertex2f(0, height);
                    glVertex2f(width, height);
                    glVertex2f(width, 0);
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
        glCheckError();

        glUseProgram(0);
        glCheckError();

        // done; clean up.
#ifdef USE_OSMESA
        glPopAttrib();
#endif
        for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
            if ( graph.used[buffer] && !keepsBuffer[buffer] && (graph.lastReader[buffer] == tab) ) {
                recycleTexture(shadertoy->buffers, images[NBINPUTS + buffer].texture); // for the next buffers
            }
        }
        if (isBuffer) {
            images[NBINPUTS + tab] = image;
        }
    }; // renderTab

    // A shader with feedback: its buffers, from the first frame that isn't kept to the one of this render
    const bool isBeforeFirstFrame = graph.hasFeedback && (time < firstFrame);
    if (graph.hasFeedback && !isBeforeFirstFrame && !aborted) {
        ShadertoyShader::Buffers& kept = shadertoy->buffers;
        const long long lastFrame = (long long)std::floor(time);
        // what the buffers read from the host
        FrameUses uses;
        uses.mouse = uses.date = false;
        uses.params.assign(paramCount, false);
        bool readsInput[NBINPUTS] = {};
        bool readsInputs = false;
        [[maybe_unused]] bool inputMipmap[NBINPUTS] = {};
        bool readsSizes = false; // of the inputs that they don't read
        for (int tab = 0; tab < NBBUFFERS; ++tab) {
            if (!graph.used[tab]) {
                continue;
            }
            const ShadertoyShader::Pass& pass = shadertoy->passes[tab];
            uses.mouse = uses.mouse || (pass.iMouseLoc >= 0);
            uses.date = uses.date || (pass.iDateLoc >= 0);
            readsSizes = readsSizes || (pass.iChannelResolutionLoc >= 0) || (pass.iChannelOffsetLoc >= 0);
            for (unsigned i = 0; i < paramCount; ++i) {
                uses.params[i] = uses.params[i] || (pass.iParamLoc[i] >= 0);
            }
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                const int input = channels[tab][i].input;
                if ( (pass.iChannelLoc[i] >= 0) && (input < NBINPUTS) && inputConnected[input] ) {
                    readsInput[input] = readsInputs = true;
                    inputMipmap[input] = inputMipmap[input] || (channels[tab][i].filter == eFilterMipmap) || (channels[tab][i].filter == eFilterAnisotropic);
                }
            }
        }
        // The values that a frame depends on are compared with those of the kept one: a host doesn't tell everything that
        // changes them, e.g. an expression, or the bounding box of an input.
        const auto frameSizes = [&](double frameTime) {
                                    std::array<OfxRectI, NBINPUTS> sizes = {};
                                    for (unsigned i = 0; readsSizes && i < NBINPUTS; ++i) {
                                        if (inputConnected[i] && !readsInput[i]) {
                                            OFX::Coords::toPixelEnclosing(_srcClips[i]->getRegionOfDefinition(frameTime), rs, _srcClips[i]->getPixelAspectRatio(), &sizes[i]);
                                        }
                                    }

                                    return sizes;
                                };
        const auto frameKey = [&](const FrameValues& frame, const std::array<OfxRectI, NBINPUTS>& sizes) {
                                  std::vector<double> key = {(double)frame.bounds.x1, (double)frame.bounds.y1, (double)frame.bounds.x2, (double)frame.bounds.y2};
                                  if (uses.mouse) {
                                      key.insert(key.end(), frame.mouse, frame.mouse + 4);
                                  }
                                  if (uses.date) {
                                      key.insert(key.end(), frame.date, frame.date + 4);
                                  }
                                  for (unsigned i = 0; i < paramCount; ++i) {
                                      if (uses.params[i]) {
                                          key.push_back(frame.params[i].i);
                                          key.insert(key.end(), frame.params[i].f, frame.params[i].f + 4);
                                      }
                                  }
                                  for (unsigned i = 0; readsSizes && i < NBINPUTS; ++i) {
                                      key.insert( key.end(), {(double)sizes[i].x1, (double)sizes[i].y1, (double)sizes[i].x2, (double)sizes[i].y2} );
                                  }

                                  return key;
                              };
        const auto isSame = [](const std::vector<double>& a, const std::vector<double>& b) { // (also for NaN and -0)
                                return ( a.size() == b.size() ) && (std::memcmp( a.data(), b.data(), a.size() * sizeof(double) ) == 0);
                            };
        std::vector<double> key = {(double)_feedbackResets, (double)imageShaderUniformsID, (double)firstFrame, fps, rs.x, rs.y, readsInputs ? (double)args.renderView : 0.};
        for (int tab = 0; tab < NBBUFFERS; ++tab) {
            for (unsigned i = 0; graph.used[tab] && i < NBINPUTS; ++i) {
                key.insert( key.end(), {(double)channels[tab][i].input, (double)channels[tab][i].filter, (double)channels[tab][i].wrap} );
            }
        }
        for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
            key.push_back(keepsBuffer[buffer]);
        }
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            key.push_back(inputConnected[i]);
        }

        // the first frame to render
        const unsigned int sequence = _sequence;
        bool isKept = isSame(key, kept.key) && ( kept.frames.size() <= (std::size_t)(lastFrame - firstFrame + 1) ) && !kept.frames.empty();
        if (readsInputs) {
            // the plug-in can't tell if an input has changed, but it doesn't within a sequence
            isKept = isKept && _inSequence && (sequence == kept.sequence);
        }
        for (std::size_t i = 0; isKept && i < kept.frames.size(); ++i) {
            const double frameTime = firstFrame + (double)i;
            isKept = isSame( frameKey( readFrame(frameTime, uses), frameSizes(frameTime) ), kept.frames[i] );
        }
        long long nextFrame = firstFrame + ( isKept ? (long long)kept.frames.size() : 0 );
        const int maxReplay = _maxReplay->getValue();
        if (lastFrame - nextFrame > maxReplay) {
            const std::string frames = std::to_string(lastFrame - nextFrame);
            failWithMessage("Frame " + std::to_string(lastFrame) + " needs the " + frames + " frames before it, from " +
                            ( (nextFrame == firstFrame) ? "Start Frame (" + std::to_string(firstFrame) + ')' : "frame " + std::to_string(nextFrame) ) +
                            ", and Max Replay is " + std::to_string(maxReplay) + ". " +
                            (readsInputs ? "A buffer reads an input of the node, so in most hosts each render computes all the frames from Start Frame again. Set Max Replay to the number of frames from Start Frame to the last frame that you need, set Start Frame closer, or let only Image read the inputs." :
                             "Set Max Replay to " + frames + " or more, set Start Frame closer to this frame, or render the frames in order from Start Frame.") );
        }

        // Several frames at once, without a call to the host, if they don't read the inputs of the node. Each time, wait for
        // the GPU, so that the host can abort the render.
        int batch = 1;
        bool canKeep = true; // the frames of this render, for the next one
        while (nextFrame <= lastFrame && !aborted) {
            const auto start = std::chrono::steady_clock::now();
            const int count = readsInputs ? 1 : (int)(std::min)( (long long)batch, lastFrame - nextFrame + 1 );
            std::vector<FrameValues> frames(count);
            std::vector<std::array<OfxRectI, NBINPUTS> > sizes(count);
            for (int i = 0; i < count; ++i) {
                frames[i] = readFrame( (double)(nextFrame + i), uses );
                sizes[i] = frameSizes( (double)(nextFrame + i) );
            }
            OFX::auto_ptr<const OFX::ImageBase> frameSrc[NBINPUTS];
            for (unsigned i = 0; i < NBINPUTS; ++i) {
                if (readsInput[i]) {
#ifdef USE_OPENGL
                    if (args.openGLEnabled) {
                        frameSrc[i].reset( loadInputTexture(*_srcClips[i], (double)nextFrame) );
                    } else
#endif
                    {
                        frameSrc[i].reset( _srcClips[i]->fetchImage( (double)nextFrame ) );
                    }
                    // Without an image, the input is black. If it should have one (the host aborts, or the node before this
                    // one failed), the next render must not go on from this frame.
                    if ( !frameSrc[i].get() && !OFX::Coords::rectIsEmpty( clipRegion(i, (double)nextFrame) ) ) {
                        canKeep = false;
                    }
                }
            }
            if (readsInputs) {
#ifdef USE_OSMESA
                makeCurrent(); // the host may have rendered another node that uses OSMesa, in this thread
#endif
                aborted = abort();
                if (aborted) {
                    break;
                }
            }
#ifdef USE_OPENGL
            if (readsInputs && !offScreen) {
                std::vector<OFX::OGLInput> inputs(NBINPUTS);
                for (unsigned i = 0; i < NBINPUTS; ++i) {
                    if ( frameSrc[i].get() ) {
                        const OFX::Texture& texture = static_cast<const OFX::Texture&>(*frameSrc[i]);
                        inputs[i].target = (unsigned int)texture.getTarget();
                        inputs[i].index = (unsigned int)texture.getIndex();
                        inputs[i].isAlpha = (texture.getPixelComponents() == OFX::ePixelComponentAlpha);
                        inputs[i].mipmap = inputMipmap[i];
                    }
                }
                render.emplace(*shadertoy->context, 1, 1, inputs); // (it has no output, and is abandoned)
            } else {
                render.emplace(*shadertoy->context);
            }
            if (!*render) {
                failRender();
            }
#else
            for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) { // (OGLRender does it)
            }
#endif
            bufferFramebuffer = objects.newFramebuffer();
            if (!canKeep) {
                kept.frames.clear();
            }
            if (!isKept) {
                // the buffers before the first frame are black and transparent
                isKept = true;
                kept.key = key;
                kept.frames.clear();
                for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
                    ShadertoyShader::InputImage& image = kept.images[buffer];
                    recycleTexture(kept, image.texture);
                    image = ShadertoyShader::InputImage();
                    if (graph.readsPrevious[buffer]) {
                        const OfxRectI& bounds = frames[0].bounds;
                        image.exists = true;
                        image.bounds = bounds;
                        image.texture = acquireTexture(kept, bounds.x2 - bounds.x1, bounds.y2 - bounds.y1);
                        glBindFramebuffer(GL_FRAMEBUFFER, bufferFramebuffer);
                        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, image.target, image.texture, 0);
                        glClearColor(0.f, 0.f, 0.f, 0.f);
                        glClear(GL_COLOR_BUFFER_BIT); // (renderTab() tells if it can't be rendered to)
                    }
                }
            }
            kept.sequence = sequence;
            for (int n = 0; n < count && !aborted; ++n) {
                ShadertoyShader::InputImage images[NBINPUTS + NBBUFFERS];
                for (unsigned i = 0; i < NBINPUTS; ++i) {
                    ShadertoyShader::InputImage& image = images[i];
                    image.exists = inputConnected[i];
                    if ( frameSrc[i].get() ) {
                        image.bounds = frameSrc[i]->getBounds();
                        if (offScreen) {
                            image.texture = loadInput( image.target, static_cast<const OFX::Image&>(*frameSrc[i]) );
                        }
                    } else {
                        image.exists = image.exists && !readsInput[i]; // (the host has no image at this frame: black)
                        image.bounds = sizes[n][i];
                    }
                }
                for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
                    ShadertoyShader::InputImage& image = images[NBINPUTS + buffer];
                    if (graph.readsPrevious[buffer]) {
                        image = kept.images[buffer];
                    } else if (shadertoy->passes[buffer].program) {
                        image.exists = true; // (its size, see below)
                        image.bounds = frames[n].bounds;
                    }
                }
                for (int tab = 0; tab < NBBUFFERS && !aborted; ++tab) {
                    if (graph.used[tab]) {
                        renderTab(tab, frames[n], images);
                    }
                }
                if (!aborted) { // (else the frame before is still there)
                    for (int buffer = 0; buffer < NBBUFFERS; ++buffer) {
                        if (keepsBuffer[buffer]) {
                            kept.images[buffer] = images[NBINPUTS + buffer];
                        }
                    }
                    if (canKeep) {
                        kept.frames.push_back( frameKey(frames[n], sizes[n]) );
                    }
                    ++nextFrame;
                }
                for (ShadertoyShader::Buffers::Texture& t : kept.textures) {
                    t.used = std::any_of(kept.images, kept.images + NBBUFFERS, [&t](const ShadertoyShader::InputImage& image) { return image.texture == t.texture; });
                }
            }
            if (nextFrame <= lastFrame && !aborted) {
                glFinish();
            }
            const GLenum error = glGetError(); // e.g. no memory for the mipmaps
            if (error != GL_NO_ERROR) {
                releaseBuffers(kept);
                failWithMessage( "The buffers can't be rendered: " + ( (error == GL_OUT_OF_MEMORY) ? "not enough memory" : "OpenGL error " + std::to_string(error) ) );
            }
            objects.release();
#ifdef USE_OPENGL
            render.reset();
#endif
            if (nextFrame <= lastFrame) {
                aborted = aborted || abort();
                const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                batch = (elapsed < 0.02) ? (std::min)(2 * batch, 64) : (std::max)(1, batch / 2);
            }
        }
    }

    // the inputs of the node that the shader reads
    bool srcUsed[NBINPUTS] = {};
    [[maybe_unused]] bool srcMipmap[NBINPUTS] = {};
    for (int tab = 0; tab < NBTABS; ++tab) { // (the buffers of a shader with feedback are rendered already)
        for (unsigned i = 0; graph.used[tab] && i < NBINPUTS; ++i) {
            const int input = channels[tab][i].input;
            if ( !(graph.hasFeedback && tab != eTabImage) && (shadertoy->passes[tab].iChannelLoc[i] >= 0) && (input < NBINPUTS) && src[input].get() ) {
                srcUsed[input] = true;
                srcMipmap[input] = srcMipmap[input] || (channels[tab][i].filter == eFilterMipmap) || (channels[tab][i].filter == eFilterAnisotropic);
            }
        }
    }

#ifdef USE_OPENGL
    std::vector<OFX::OGLInput> inputs(NBINPUTS);
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        if (srcUsed[i]) {
            inputs[i].target = srcTarget[i];
            inputs[i].index = srcIndex[i];
            inputs[i].isAlpha = (format == GL_ALPHA);
            inputs[i].mipmap = srcMipmap[i];
        }
    }
    if (offScreen) {
        render.emplace(*shadertoy->context);
    } else {
        render.emplace(*shadertoy->context, w, h, inputs);
    }
    if (!*render) {
        failRender();
    }
#endif
    if (offScreen) {
        // (OpenGL off-screen rendering or OSMesa)
#ifdef USE_OPENGL
        // create a framebuffer to render to (OpenGL off-screen rendering only)
        // see https://www.khronos.org/opengl/wiki/Framebuffer_Object_Extension_Examples
        OfxRectI dstBounds = dst->getBounds();
        const GLuint dstIndex = objects.newTexture();
        assert(dstIndex > 0);
        glBindTexture(GL_TEXTURE_2D, dstIndex);
        glTexImage2D(GL_TEXTURE_2D, 0, textureInternalFormat(GL_RGBA, type), dstBounds.x2 - dstBounds.x1,
                     dstBounds.y2 - dstBounds.y1, 0, GL_RGBA, type, NULL);
        //-------------------------
        const GLuint dstFrameBuffer = objects.newFramebuffer();
        glBindFramebuffer(GL_FRAMEBUFFER, dstFrameBuffer);
        //Attach 2D texture to this FBO
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, dstIndex, 0);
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
        render->setOutput(dstFrameBuffer, w, h);

        glCheckError();
#endif

        // Non-power-of-two textures are supported if the GL version is 2.0 or greater, or if the implementation exports the GL_ARB_texture_non_power_of_two extension. (Mesa does, of course)
        for (unsigned i = 0; i < NBINPUTS; ++i) {
            if (srcUsed[i]) {
                srcIndex[i] = loadInput(srcTarget[i], *srcImage[i]);
            }
        }
        glCheckError();
    }

    //--------------------------------------------
    // START of the actual OpenGL rendering code

    ShadertoyShader::InputImage images[NBINPUTS + NBBUFFERS];
    for (unsigned i = 0; i < NBINPUTS; ++i) {
        ShadertoyShader::InputImage& image = images[i];
        image.target = srcTarget[i];
        image.texture = srcIndex[i];
        image.exists = (src[i].get() != NULL);
        if (image.exists) {
            image.bounds = src[i]->getBounds();
        }
    }
    for (int tab = 0; tab < NBBUFFERS; ++tab) {
        if (keepsBuffer[tab]) {
            images[NBINPUTS + tab] = shadertoy->buffers.images[tab];
        } else if (shadertoy->passes[tab].program) {
            // a tab may use the size of a buffer that it doesn't read, and that is then not rendered
            images[NBINPUTS + tab].exists = true;
            images[NBINPUTS + tab].bounds = frame.bounds;
        }
    }
    if (usesBuffers && !graph.hasFeedback) {
        bufferFramebuffer = objects.newFramebuffer();
    }
    for (int tab = graph.hasFeedback ? (int)eTabImage : 0; tab < NBTABS && !aborted && !isBeforeFirstFrame; ++tab) {
        if (graph.used[tab]) {
            renderTab(tab, frame, images);
        }
    }
#ifdef USE_OSMESA
    if (isBeforeFirstFrame) {
        glClearColor(0.f, 0.f, 0.f, 0.f); // (OGLRender clears the output)
        glClear(GL_COLOR_BUFFER_BIT);
    }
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
            glFinish(); // waits for all previously submitted commands to complete executing
        }
        glCheckError();

#ifdef USE_OPENGL
        // (OpenGL off-screen rendering only)
        // Read back the framebuffer content (OpenGL off-screen rendering only)
        if (!aborted) {
            // Copy pixels back into the destination.
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, w, h, GL_RGBA, type, rgba.empty() ? dstImage->getPixelAddress(renderWindow.x1, renderWindow.y1) : rgba.data());
        }

#endif
        if ( !aborted && dstImage && !rgba.empty() ) {
            copyToImage(rgba, renderWindow, dstImage);
        }
    }
    objects.release(); // in their context, which finish() leaves
    if (!graph.hasFeedback) {
        releaseBuffers(shadertoy->buffers);
    }
#ifdef USE_OPENGL
    if (!aborted) {
        if ( !render->finish() ) {
            failRender();
        }
    }
    render.reset();
    contextDataLock = std::unique_lock<std::timed_mutex>();
#endif

#ifdef USE_OSMESA
    // detach the buffer and make osmesa available for other renders
    osmesaReleaser.release();
    feedbackTurn.end();
#endif // ifdef USE_OSMESA
    if ( !aborted && _renderFailed.exchange(false) ) {
        clearPersistentMessage();
    }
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

#ifdef USE_OPENGL
std::unique_ptr<OFX::OGLContext>
ShadertoyPlugin::createOpenGLContext(ShaderLanguageEnum language,
                                     std::string& error)
{
    return (language == eShaderLanguageWebGL2) ? OFX::OGLContext::create(OFX::OGLContext::eKindCore, 3, 3, error) :
           OFX::OGLContext::create(OFX::OGLContext::eKindLegacy, 2, 1, error);
}

#endif // USE_OPENGL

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
#ifdef USE_OPENGL
void*
ShadertoyPlugin::contextAttached(bool createContextData)
{
#ifdef DEBUG
    if (OFX::getImageEffectHostDescription()->isNatron && !createContextData) {
        DPRINT( ("ERROR: Natron did not ask to create context data\n") );
    }
#endif
    // (the OFX::OGLContext is made by the first render, which knows the language)
    if (!createContextData) {
        contextDetached(NULL);

        return NULL;
    }
    OpenGLContextData* const contextData = new OpenGLContextData;
    contextData->imageShader = new ShadertoyShader;

    return contextData;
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
    std::unique_lock<std::timed_mutex> lock(_openGLContextDataMutex, std::defer_lock);
    if (!contextData) {
        lock.lock();
    }
    // Shadertoy:
    // The spec says the host calls this with the same OpenGL context active as in
    // kOfxActionOpenGLContextAttached, so this is where the GL program can be deleted
    // (deleting the ShadertoyShader alone leaked the program on each detach).
    OpenGLContextData* const data = contextData ? (OpenGLContextData*)contextData : &_openGLContextData;
    ShadertoyShader* const shader = (ShadertoyShader*)data->imageShader;
    deleteShaderPrograms(shader);
    if (contextData) {
        delete shader;
        delete data;
    } else {
        // the single context data is kept, but its program belonged to the detached context
        shader->context.reset();
    }
}

#endif // USE_OPENGL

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

