/* -*- mode: c++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4; -*- */
/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of openfx-supportext <https://github.com/NatronGitHub/openfx-supportext>,
 * (C) 2018-2027 The Natron Developers
 *
 * openfx-supportext is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-supportext is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-supportext.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

/*
 * An OpenGL core-profile context for a plug-in on macOS, and images shared with the host's context (an empty file
 * elsewhere).
 *
 * It includes the system's OpenGL headers, not glad.h: the functions are those of the OpenGL framework in both
 * contexts, and nothing has to be loaded.
 */

#include "ofxsOGLCoreContext.h"

#ifdef __APPLE__

#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION
#endif
#include <type_traits>

#include <CoreFoundation/CoreFoundation.h>
#include <IOSurface/IOSurface.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/CGLIOSurface.h>
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>

// (the forward declarations of the header name the same types as the system's)
static_assert(std::is_same<CGLContextObj, _CGLContextObject*>::value, "CGLContextObj");
static_assert(std::is_same<std::remove_cv<std::remove_pointer<IOSurfaceRef>::type>::type, __IOSurface>::value, "IOSurfaceRef");

namespace OFX {
namespace {
struct CFReleaser
{
    void operator()(const void* object) const { CFRelease(object); }
};

typedef std::unique_ptr<std::remove_pointer<CFNumberRef>::type, CFReleaser> NumberPtr;
typedef std::unique_ptr<std::remove_pointer<CFMutableDictionaryRef>::type, CFReleaser> DictionaryPtr;

// glGetError() returns one error at a time; the limit is for a context that is lost
void
clearErrors()
{
    for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {
    }
}

// The OpenGL 2.1 state that copyFromHost() changes, restored at the end of the scope, where the errors are cleared too.
// The matrices are not pushed: the stacks may have only two levels. It is false, and nothing may be changed, if the
// attributes can't be pushed: their stack is full, or the context has a core profile.
class HostState
{
public:
    HostState()
    {
        glGetIntegerv(GL_CURRENT_PROGRAM, &_program);
        glPushAttrib(GL_ALL_ATTRIB_BITS);
        _pushed = (glGetError() == GL_NO_ERROR);
        if (!_pushed) {
            return;
        }
        _discard = glIsEnabled(GL_RASTERIZER_DISCARD_EXT); // glPopAttrib() doesn't restore it
        glActiveTexture(GL_TEXTURE0);
        glGetFloatv(GL_TEXTURE_MATRIX, _texture);
        glGetFloatv(GL_PROJECTION_MATRIX, _projection);
        glGetFloatv(GL_MODELVIEW_MATRIX, _modelview);
    }

    ~HostState()
    {
        if (!_pushed) {
            return;
        }
        glActiveTexture(GL_TEXTURE0);
        glMatrixMode(GL_TEXTURE);
        glLoadMatrixf(_texture);
        glMatrixMode(GL_PROJECTION);
        glLoadMatrixf(_projection);
        glMatrixMode(GL_MODELVIEW);
        glLoadMatrixf(_modelview);
        glPopAttrib(); // also the matrix mode, the active texture unit and the texture bindings
        if (_discard) {
            glEnable(GL_RASTERIZER_DISCARD_EXT);
        }
        glUseProgram( (GLuint)_program );
        clearErrors();
    }

    explicit operator bool() const { return _pushed; }

    HostState(const HostState&) = delete;
    HostState& operator=(const HostState&) = delete;

private:
    bool _pushed = false;
    GLboolean _discard = GL_FALSE;
    GLint _program = 0;
    GLfloat _texture[16] = {};
    GLfloat _projection[16] = {};
    GLfloat _modelview[16] = {};
};

// A framebuffer with the image as its color buffer, bound to target (GL_READ_FRAMEBUFFER or GL_DRAW_FRAMEBUFFER)
// during its lifetime. Then the previous one is bound again, and the errors are cleared.
class ImageFramebuffer
{
public:
    ImageFramebuffer(const OGLSharedImage& image,
                     GLenum target)
        : _target(target)
        , _texture( image.createTexture() )
    {
        glGetIntegerv( (target == GL_READ_FRAMEBUFFER) ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING, &_previous );
        glGenFramebuffers(1, &_framebuffer);
        glBindFramebuffer(_target, _framebuffer);
        glFramebufferTexture2D(_target, GL_COLOR_ATTACHMENT0, GL_TEXTURE_RECTANGLE_ARB, _texture, 0);
    }

    ~ImageFramebuffer()
    {
        glBindFramebuffer(_target, (GLuint)_previous);
        glDeleteFramebuffers(1, &_framebuffer);
        glDeleteTextures(1, &_texture);
        clearErrors();
    }

    explicit operator bool() const
    {
        return _texture != 0 && glCheckFramebufferStatus(_target) == GL_FRAMEBUFFER_COMPLETE;
    }

    ImageFramebuffer(const ImageFramebuffer&) = delete;
    ImageFramebuffer& operator=(const ImageFramebuffer&) = delete;

private:
    GLenum _target;
    GLuint _texture;
    GLuint _framebuffer = 0;
    GLint _previous = 0;
};
} // anonymous namespace

std::unique_ptr<OGLCoreContext>
OGLCoreContext::create()
{
    // a hardware renderer, else any (a virtual machine may only have the software one)
    const CGLPixelFormatAttribute hardware[] = {
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core,
        kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute)0
    };
    const CGLPixelFormatAttribute any[] = {
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_3_2_Core, (CGLPixelFormatAttribute)0
    };
    CGLPixelFormatObj pixelFormat = nullptr;
    GLint count = 0;
    if ( (CGLChoosePixelFormat(hardware, &pixelFormat, &count) != kCGLNoError) || !pixelFormat ) {
        CGLChoosePixelFormat(any, &pixelFormat, &count);
    }
    if (!pixelFormat) {
        return nullptr;
    }
    CGLContextObj context = nullptr;
    CGLCreateContext(pixelFormat, nullptr, &context);
    CGLReleasePixelFormat(pixelFormat);

    return std::unique_ptr<OGLCoreContext>(context ? new OGLCoreContext(context) : nullptr);
}

OGLCoreContext::~OGLCoreContext()
{
    CGLReleaseContext(_context);
}

OGLCoreContext::Scope::Scope(const OGLCoreContext& context)
    : _context(context._context)
    , _previous( CGLGetCurrentContext() )
    , _current(false)
{
    CGLLockContext(_context);
    _current = (CGLSetCurrentContext(_context) == kCGLNoError);
    if (!_current) {
        CGLUnlockContext(_context);
    }
}

OGLCoreContext::Scope::~Scope()
{
    if (_current) {
        glFlush();
        CGLSetCurrentContext(_previous);
        CGLUnlockContext(_context);
    }
}

OGLSharedImage::OGLSharedImage()
    : _surface(nullptr)
    , _format(eFormatFloat)
    , _width(0)
    , _height(0)
{
}

OGLSharedImage::~OGLSharedImage()
{
    if (_surface) {
        CFRelease(_surface);
    }
}

bool
OGLSharedImage::setSize(FormatEnum format,
                        int width,
                        int height)
{
    if ( _surface && (format == _format) && (width == _width) && (height == _height) ) {
        return true;
    }
    if (_surface) {
        CFRelease(_surface);
        _surface = nullptr;
    }
    _format = format;
    _width = width;
    _height = height;
    if ( (width <= 0) || (height <= 0) ) {
        return false;
    }
    const int pixelFormat = (format == eFormatHalf) ? 'RGhA' : 'RGfA';
    const int bytesPerPixel = (format == eFormatHalf) ? 8 : 16;
    const struct
    {
        CFStringRef key;
        const int* value;
    } entries[] = {
        {kIOSurfaceWidth, &width}, {kIOSurfaceHeight, &height},
        {kIOSurfacePixelFormat, &pixelFormat}, {kIOSurfaceBytesPerElement, &bytesPerPixel}
    };
    const DictionaryPtr properties( CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks) );
    for (const auto& entry : entries) {
        const NumberPtr number( CFNumberCreate(nullptr, kCFNumberIntType, entry.value) );
        CFDictionarySetValue( properties.get(), entry.key, number.get() );
    }
    _surface = IOSurfaceCreate( properties.get() );

    return _surface != nullptr;
}

unsigned int
OGLSharedImage::createTexture() const
{
    if (!_surface) {
        return 0;
    }
    GLint previous = 0;
    GLuint texture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_RECTANGLE_ARB, &previous);
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_RECTANGLE_ARB, texture);
    const bool half = (_format == eFormatHalf);
    const CGLError error = CGLTexImageIOSurface2D(CGLGetCurrentContext(), GL_TEXTURE_RECTANGLE_ARB, half ? GL_RGBA16F_ARB : GL_RGBA32F_ARB,
                                                  _width, _height, GL_RGBA, half ? GL_HALF_FLOAT_ARB : GL_FLOAT, _surface, 0);
    glBindTexture(GL_TEXTURE_RECTANGLE_ARB, (GLuint)previous);
    if (error != kCGLNoError) {
        glDeleteTextures(1, &texture);
        clearErrors();

        return 0;
    }

    return texture;
}

// The texture is drawn, not blitted, since an Alpha one can't be in a framebuffer of this context. The fixed-function
// pipeline copies the values as they are to a floating-point framebuffer.
bool
OGLSharedImage::copyFromHost(FormatEnum format,
                             unsigned int target,
                             unsigned int texture)
{
    clearErrors();
    const HostState state;
    if (!state) {
        return false;
    }

    GLint units = 1;
    glGetIntegerv(GL_MAX_TEXTURE_UNITS, &units);
    for (GLint i = units - 1; i >= 0; --i) { // ends with unit 0
        glActiveTexture(GL_TEXTURE0 + i);
        for (GLenum capability : {GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D, GL_TEXTURE_CUBE_MAP, GL_TEXTURE_RECTANGLE_ARB}) {
            glDisable(capability);
        }
    }
    for (GLenum capability : {GL_ALPHA_TEST, GL_BLEND, GL_COLOR_LOGIC_OP, GL_COLOR_SUM, GL_CULL_FACE, GL_DEPTH_TEST, GL_FOG, GL_LIGHTING,
                              GL_POLYGON_STIPPLE, GL_SCISSOR_TEST, GL_STENCIL_TEST, GL_TEXTURE_GEN_S, GL_TEXTURE_GEN_T, GL_TEXTURE_GEN_R,
                              GL_TEXTURE_GEN_Q, GL_CLIP_PLANE0, GL_CLIP_PLANE1, GL_CLIP_PLANE2, GL_CLIP_PLANE3, GL_CLIP_PLANE4,
                              GL_CLIP_PLANE5, GL_VERTEX_PROGRAM_ARB, GL_FRAGMENT_PROGRAM_ARB, GL_RASTERIZER_DISCARD_EXT}) {
        glDisable(capability);
    }
    glUseProgram(0);
    glClampColorARB(GL_CLAMP_FRAGMENT_COLOR_ARB, GL_FALSE);
    clearErrors(); // from the states of an extension that the renderer doesn't have
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    for (GLenum matrix : {GL_TEXTURE, GL_PROJECTION, GL_MODELVIEW}) {
        glMatrixMode(matrix);
        glLoadIdentity();
    }

    GLint width = 0;
    GLint height = 0;
    glEnable(target);
    glBindTexture(target, texture);
    glGetTexLevelParameteriv(target, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(target, 0, GL_TEXTURE_HEIGHT, &height);
    if ( !setSize(format, width, height) ) {
        return false;
    }
    const ImageFramebuffer framebuffer(*this, GL_DRAW_FRAMEBUFFER);
    if (!framebuffer) {
        return false;
    }
    struct
    {
        GLenum name;
        GLint value; // for the copy, then the host's
    } parameters[] = {{GL_TEXTURE_BASE_LEVEL, 0}, {GL_TEXTURE_MIN_FILTER, GL_NEAREST}, {GL_TEXTURE_MAG_FILTER, GL_NEAREST}};
    for (auto& parameter : parameters) {
        const GLint value = parameter.value;
        glGetTexParameteriv(target, parameter.name, &parameter.value);
        glTexParameteri(target, parameter.name, value);
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glColor4f(0.f, 0.f, 0.f, 1.f); // the channels that the texture does not have
    glViewport(0, 0, width, height);
    const GLfloat s = (target == GL_TEXTURE_RECTANGLE_ARB) ? (GLfloat)width : 1.f;
    const GLfloat t = (target == GL_TEXTURE_RECTANGLE_ARB) ? (GLfloat)height : 1.f;
    glBegin(GL_QUADS);
    glTexCoord2f(0.f, 0.f);
    glVertex2f(-1.f, -1.f);
    glTexCoord2f(s, 0.f);
    glVertex2f(1.f, -1.f);
    glTexCoord2f(s, t);
    glVertex2f(1.f, 1.f);
    glTexCoord2f(0.f, t);
    glVertex2f(-1.f, 1.f);
    glEnd();
    glFlush(); // before the core context reads the image
    for (const auto& parameter : parameters) {
        glTexParameteri(target, parameter.name, parameter.value);
    }

    return glGetError() == GL_NO_ERROR;
}

bool
OGLSharedImage::copyToHost(int x,
                           int y) const
{
    clearErrors();
    const ImageFramebuffer framebuffer(*this, GL_READ_FRAMEBUFFER);
    if (!framebuffer) {
        return false;
    }
    glBlitFramebuffer(0, 0, _width, _height, x, y, x + _width, y + _height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glFlush(); // before the core context's next render into the image

    return glGetError() == GL_NO_ERROR;
}

bool
OGLSharedImage::copyToTexture(unsigned int target,
                              int internalFormat) const
{
    clearErrors();
    const ImageFramebuffer framebuffer(*this, GL_READ_FRAMEBUFFER);
    if (!framebuffer) {
        return false;
    }
    glCopyTexImage2D(target, 0, (GLenum)internalFormat, 0, 0, _width, _height, 0);

    return glGetError() == GL_NO_ERROR;
}
} // namespace OFX

#endif // __APPLE__
