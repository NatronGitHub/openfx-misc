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

#ifndef openfx_supportext_ofxsOGLCoreContext_h
#define openfx_supportext_ofxsOGLCoreContext_h

/*
 * macOS only: an OpenGL core-profile context for a plug-in, and images that it shares with the host's context.
 *
 * On macOS, the context that an OFX host gives for an OpenGL render has OpenGL 2.1 and GLSL 1.20. OpenGL 3.3 and 4.1
 * are only in core-profile contexts, which can't share objects with it (CGLCreateContext: "invalid share context").
 * A texture of each context can have the same IOSurface as its storage, though, so that images go from one context to
 * the other in GPU memory. On other systems, a plug-in uses the host's context, and this header declares nothing.
 *
 * An OpenGL render with these classes, in the host's context at the start:
 *   if ( !input.copyFromHost(format, target, texture) || !output.setSize(format, w, h) ) { fail, or fall back }
 *   {
 *       OFX::OGLCoreContext::Scope scope(*context); // the core context is current
 *       if (!scope) { fail, or fall back }
 *       input.copyToTexture(GL_TEXTURE_2D, internalFormat);  // to the texture bound there, for the shader
 *       GLuint t = output.createTexture(); // attach it to a framebuffer, render, delete it
 *   }   // the host's context is current again
 *   output.copyToHost(x, y);
 *
 * - Contexts: each function says which context it needs. The context that was current is current again at the end of a
 *   Scope, on every path, exceptions included. Don't call the host in a Scope: its functions expect its context.
 * - Errors: no function throws. A failure is a null pointer, 0 or false, and leaves the host's state as it was. The copies,
 *   and a createTexture() that fails, clear the OpenGL errors of the current context, the earlier ones included.
 * - Threads: any thread can use them, one at a time. A Scope locks its context. The images have no lock: the caller
 *   has one render at a time use them.
 * - Order: copyFromHost(), copyToHost() and the end of a Scope call glFlush(), and nothing waits for the GPU. What one
 *   context has written in an image is then what the other one reads: CGLIOSurface.h says so, for a glFlush() and then a
 *   new binding, which each function here and each createTexture() makes. What one context has read, in a copy or in a
 *   Scope, is not changed by a later write of the other one: Apple doesn't document this, and only the glFlush() is
 *   relied on. A texture of createTexture() that is kept must be bound again after the other context has written.
 * - Lifetime: destroy the objects before the plug-in is unloaded (e.g. in the contextDetached or destroyInstance
 *   action). They can be destroyed in any order, with any context current, or none. There is no static object.
 */
#ifdef __APPLE__

#include <memory>

// the types of CGL and IOSurface, without their headers, which would clash with glad.h
struct _CGLContextObject;
struct __IOSurface;

namespace OFX {
/** @brief An OpenGL core-profile context (3.2 or later: macOS gives 4.1), without a drawable. */
class OGLCoreContext
{
public:
    /** @brief A new context, or null if the system can't make one. The current context doesn't change. */
    static std::unique_ptr<OGLCoreContext> create();

    ~OGLCoreContext();

    OGLCoreContext(const OGLCoreContext&) = delete;
    OGLCoreContext& operator=(const OGLCoreContext&) = delete;

    /** @brief Makes the context current during its lifetime, then the previous one again, after a glFlush(). */
    class Scope
    {
    public:
        explicit Scope(const OGLCoreContext& context);
        ~Scope();

        /** @brief False if the context could not be made current: then the previous one still is. */
        explicit operator bool() const { return _current; }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        _CGLContextObject* _context;
        _CGLContextObject* _previous;
        bool _current;
    };

private:
    explicit OGLCoreContext(_CGLContextObject* context)
        : _context(context)
    {
    }

    _CGLContextObject* _context;
};

/** @brief An RGBA image that the host's context and an OGLCoreContext can both read and render to. */
class OGLSharedImage
{
public:
    /** @brief The component type. Both hold values outside [0,1], infinities and NaN. The values of an 8-bit or a half image
        come back exactly from eFormatHalf (a NaN as a NaN, maybe not the same one); a 16-bit integer or a 32-bit float
        one needs eFormatFloat. */
    enum FormatEnum
    {
        eFormatHalf,
        eFormatFloat
    };

    OGLSharedImage();
    ~OGLSharedImage();

    OGLSharedImage(const OGLSharedImage&) = delete;
    OGLSharedImage& operator=(const OGLSharedImage&) = delete;

    /** @brief Give the image this format and size. Its memory is kept if it already has them, else its content is lost.
        On a failure, the image has no memory. Needs no context, so that a size above the context's largest texture
        fails only in createTexture() and the copies. */
    bool setSize(FormatEnum format, int width, int height);

    int width() const { return _width; }

    int height() const { return _height; }

    /** @brief In the host's context: copy level 0 of a texture, as a shader reads it (an Alpha texture is (0,0,0,a), an
        RGB one has alpha 1), and give the image its size. target is GL_TEXTURE_2D or GL_TEXTURE_RECTANGLE. The
        OpenGL state is restored, except a current program that the host has already deleted: OpenGL frees it. Fails if
        the host's context has a core profile, or a full attribute stack. */
    bool copyFromHost(FormatEnum format, unsigned int target, unsigned int texture);

    /** @brief In the host's context: copy the image to the draw framebuffer, with its lower left corner at pixel (x,y).
        The scissor test applies. The OpenGL state is restored. */
    bool copyToHost(int x, int y) const;

    /** @brief In the core context: copy the image to level 0 of the texture bound to target (GL_TEXTURE_2D), which
        gets the image's size and this internal format. createTexture() avoids this copy, but a rectangle texture has
        no mipmap, no repeat wrap mode, and is not a sampler2D. */
    bool copyToTexture(unsigned int target, int internalFormat) const;

    /** @brief In either context: a new GL_TEXTURE_RECTANGLE whose storage is the image, to read it or to render to it
        in a framebuffer; 0 on a failure. The caller deletes it (glDeleteTextures). The texture bound to
        GL_TEXTURE_RECTANGLE is restored. */
    unsigned int createTexture() const;

private:
    __IOSurface* _surface;
    FormatEnum _format;
    int _width;
    int _height;
};
} // namespace OFX

#endif // __APPLE__

#endif // openfx_supportext_ofxsOGLCoreContext_h
