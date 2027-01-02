"""Checks that the OpenGL renders of a plug-in leave the host's OpenGL state as it was (with ctypes, in one process).

HostGLState(plugin_binary), made before the host loads the plug-in, puts itself between the host and the plug-in. For
each OpenGL render of the plug-in between watch() and its end, it sets unusual values in the host's context, calls the
plug-in, and compares:
- the values of STATE and TEXTURE_UNIT_STATE, and the current context, before and after the render;
- the parameters of each texture that the host gives to the plug-in, between clipLoadTexture and clipFreeTexture.
It also keeps the four channels of a pixel of the last of these textures, as the plug-in leaves it.
"""

import contextlib
import ctypes
import sys
from ctypes import CFUNCTYPE, POINTER, byref, c_char_p, c_double, c_float, c_int, c_uint, c_void_p

ENTRY = CFUNCTYPE(c_int, c_char_p, c_void_p, c_void_p, c_void_p)
FETCH_SUITE = CFUNCTYPE(c_void_p, c_void_p, c_char_p, c_int)
LOAD_TEXTURE = CFUNCTYPE(c_int, c_void_p, c_double, c_char_p, c_void_p, POINTER(c_void_p))
FREE_TEXTURE = CFUNCTYPE(c_int, c_void_p)
GET_INT = CFUNCTYPE(c_int, c_void_p, c_char_p, c_int, POINTER(c_int))


class OfxHost(ctypes.Structure):
    _fields_ = [("host", c_void_p), ("fetchSuite", FETCH_SUITE)]


SET_HOST = CFUNCTYPE(None, POINTER(OfxHost))


class OfxPlugin(ctypes.Structure):
    _fields_ = [("pluginApi", c_char_p), ("apiVersion", c_int), ("pluginIdentifier", c_char_p),
                ("pluginVersionMajor", c_uint), ("pluginVersionMinor", c_uint), ("setHost", SET_HOST),
                ("mainEntry", ENTRY)]


class OpenGLRenderSuite(ctypes.Structure):
    _fields_ = [("clipLoadTexture", LOAD_TEXTURE), ("clipFreeTexture", FREE_TEXTURE), ("flushResources", c_void_p)]


PROP_GET_INT = 11  # the index of propGetInt in OfxPropertySuiteV1

TEXTURE_2D, TEXTURE_RECTANGLE, TEXTURE0 = 0x0DE1, 0x84F5, 0x84C0
MODELVIEW, TEXTURE_MATRIX_MODE = 0x1700, 0x1702
BLEND, SCISSOR_TEST, UNPACK_ROW_LENGTH, UNPACK_ALIGNMENT = 0x0BE2, 0x0C11, 0x0CF2, 0x0CF5
MIN_FILTER, MAG_FILTER, WRAP_S, WRAP_T, MAX_LEVEL, MAX_ANISOTROPY = 0x2801, 0x2800, 0x2802, 0x2803, 0x813D, 0x84FE
NEAREST, CLAMP_TO_BORDER = 0x2600, 0x812D
READ_FRAMEBUFFER, COLOR_ATTACHMENT0, RGBA, FLOAT = 0x8CA8, 0x8CE0, 0x1908, 0x1406
ALL_ATTRIB_BITS, CLIENT_ALL_ATTRIB_BITS = 0xFFFFFFFF, 0xFFFFFFFF

# name: (value of the OpenGL constant, number of values)
STATE = {
    "CURRENT_PROGRAM": (0x8B8D, 1), "VERTEX_ARRAY_BINDING": (0x85B5, 1), "ARRAY_BUFFER_BINDING": (0x8894, 1),
    "DRAW_FRAMEBUFFER_BINDING": (0x8CA6, 1), "READ_FRAMEBUFFER_BINDING": (0x8CAA, 1),
    "RENDERBUFFER_BINDING": (0x8CA7, 1), "PIXEL_PACK_BUFFER_BINDING": (0x88ED, 1),
    "PIXEL_UNPACK_BUFFER_BINDING": (0x88EF, 1), "DRAW_BUFFER": (0x0C01, 1), "READ_BUFFER": (0x0C02, 1),
    "VIEWPORT": (0x0BA2, 4), "SCISSOR_BOX": (0x0C10, 4), "SCISSOR_TEST": (SCISSOR_TEST, 1), "BLEND": (BLEND, 1),
    "BLEND_SRC": (0x0BE1, 1), "BLEND_DST": (0x0BE0, 1), "DEPTH_TEST": (0x0B71, 1), "DEPTH_FUNC": (0x0B74, 1),
    "DEPTH_WRITEMASK": (0x0B72, 1), "COLOR_WRITEMASK": (0x0C23, 4), "COLOR_CLEAR_VALUE": (0x0C22, 4),
    "CURRENT_COLOR": (0x0B00, 4), "CULL_FACE": (0x0B44, 1), "STENCIL_TEST": (0x0B90, 1), "ALPHA_TEST": (0x0BC0, 1),
    "LIGHTING": (0x0B50, 1), "POLYGON_MODE": (0x0B40, 2), "MATRIX_MODE": (0x0BA0, 1),
    "MODELVIEW_MATRIX": (0x0BA6, 16), "PROJECTION_MATRIX": (0x0BA7, 16), "MODELVIEW_STACK_DEPTH": (0x0BA3, 1),
    "PROJECTION_STACK_DEPTH": (0x0BA4, 1), "ATTRIB_STACK_DEPTH": (0x0BB0, 1),
    "CLIENT_ATTRIB_STACK_DEPTH": (0x0BB1, 1), "PACK_ALIGNMENT": (0x0D05, 1), "PACK_ROW_LENGTH": (0x0D02, 1),
    "PACK_SKIP_ROWS": (0x0D03, 1), "PACK_SKIP_PIXELS": (0x0D04, 1), "UNPACK_ALIGNMENT": (UNPACK_ALIGNMENT, 1),
    "UNPACK_ROW_LENGTH": (UNPACK_ROW_LENGTH, 1), "UNPACK_SKIP_ROWS": (0x0CF3, 1), "UNPACK_SKIP_PIXELS": (0x0CF4, 1),
    "UNPACK_SWAP_BYTES": (0x0CF0, 1), "ACTIVE_TEXTURE": (0x84E0, 1),
}
TEXTURE_UNIT_STATE = {
    "TEXTURE_BINDING_2D": (0x8069, 1), "TEXTURE_BINDING_RECTANGLE": (0x84F6, 1), "TEXTURE_2D": (TEXTURE_2D, 1),
    "TEXTURE_RECTANGLE": (TEXTURE_RECTANGLE, 1),
}
TEXTURE_PARAMETERS = {
    "MIN_FILTER": MIN_FILTER, "MAG_FILTER": MAG_FILTER, "WRAP_S": WRAP_S, "WRAP_T": WRAP_T, "BASE_LEVEL": 0x813C,
    "MAX_LEVEL": MAX_LEVEL, "MAX_ANISOTROPY": MAX_ANISOTROPY, "GENERATE_MIPMAP": 0x8191,
}


def _libraries():
    """The OpenGL library, and the function that returns the current context."""
    if sys.platform == "darwin":
        gl = ctypes.CDLL("/System/Library/Frameworks/OpenGL.framework/OpenGL")
        context = gl.CGLGetCurrentContext
    else:
        gl = ctypes.CDLL("libGL.so.1")
        context = ctypes.CDLL("libEGL.so.1").eglGetCurrentContext
    context.restype = c_void_p
    return gl, context


class HostGLState:
    def __init__(self, plugin_binary):
        self.gl, self.current_context = _libraries()
        self.errors = []  # what the renders changed
        self.renders = self.textures = 0  # what was compared
        self.pixel = None  # the first pixel (RGBA) of the last texture that the plug-in freed
        self._watching = False
        self._loaded = {}  # texture handle: (target, index, parameters)
        self._get_plugin = ctypes.CDLL(plugin_binary).OfxGetPlugin
        self._get_plugin.restype = POINTER(OfxPlugin)
        # (the plug-in and the host keep the addresses: these objects must live as long as they do)
        self._entry, self._set_host = ENTRY(self._main_entry), SET_HOST(self._wrap_host)
        self._wrap_plugin()

    @contextlib.contextmanager
    def watch(self):
        """Compare the state around the OpenGL renders in this scope (there must be no other render)."""
        self.errors, self.renders, self.textures = [], 0, 0
        self._watching = True
        try:
            yield self
        finally:
            self._watching = False

    def _wrap_plugin(self):
        plugin = self._get_plugin(0).contents
        self._real_entry = ENTRY(ctypes.cast(plugin.mainEntry, c_void_p).value)
        self._real_set_host = SET_HOST(ctypes.cast(plugin.setHost, c_void_p).value)
        plugin.mainEntry, plugin.setHost = self._entry, self._set_host

    def _wrap_host(self, host):
        real = host.contents
        self._real_fetch_suite = FETCH_SUITE(ctypes.cast(real.fetchSuite, c_void_p).value)
        properties = self._real_fetch_suite(real.host, b"OfxPropertySuite", 1)
        self._get_int = GET_INT(ctypes.cast(properties, POINTER(c_void_p))[PROP_GET_INT])
        suite = self._real_fetch_suite(real.host, b"OfxImageEffectOpenGLRenderSuite", 1)
        self._real_suite = ctypes.cast(suite, POINTER(OpenGLRenderSuite)).contents
        self._suite = OpenGLRenderSuite(LOAD_TEXTURE(self._load_texture), FREE_TEXTURE(self._free_texture),
                                        self._real_suite.flushResources)
        self._host = OfxHost(real.host, FETCH_SUITE(self._fetch_suite))
        self._real_set_host(byref(self._host))

    def _fetch_suite(self, host, name, version):
        if name == b"OfxImageEffectOpenGLRenderSuite" and version == 1:
            return ctypes.addressof(self._suite)
        return self._real_fetch_suite(host, name, version)

    def _load_texture(self, clip, time, depth, region, handle):
        status = self._real_suite.clipLoadTexture(clip, time, depth, region, handle)
        if self._watching and status == 0:
            target, index = c_int(), c_int()
            self._get_int(handle[0], b"OfxImageEffectPropOpenGLTextureTarget", 0, byref(target))
            self._get_int(handle[0], b"OfxImageEffectPropOpenGLTextureIndex", 0, byref(index))
            unusual = {MIN_FILTER: NEAREST, MAG_FILTER: NEAREST, WRAP_S: CLAMP_TO_BORDER, WRAP_T: CLAMP_TO_BORDER,
                       MAX_LEVEL: 0, MAX_ANISOTROPY: 2}
            texture = (target.value, index.value)
            self._loaded[handle[0]] = (texture, self._texture_parameters(*texture, unusual))
        return status

    def _free_texture(self, handle):
        texture, before = self._loaded.pop(handle, (None, None))
        if texture:
            self._compare("texture %d" % texture[1], before, self._texture_parameters(*texture))
            self.pixel = self._first_pixel(*texture)
            self.textures += 1
        return self._real_suite.clipFreeTexture(handle)

    def _first_pixel(self, target, index):
        """The RGBA of the first pixel of a texture (read with a framebuffer)."""
        gl = self.gl
        read_framebuffer, framebuffer, pixel = int(self._get(0x8CAA, 1)[0]), c_uint(), (c_float * 4)()
        gl.glGenFramebuffers(1, byref(framebuffer))
        gl.glBindFramebuffer(READ_FRAMEBUFFER, framebuffer)
        gl.glFramebufferTexture2D(READ_FRAMEBUFFER, COLOR_ATTACHMENT0, target, index, 0)
        gl.glReadPixels(0, 0, 1, 1, RGBA, FLOAT, pixel)
        gl.glBindFramebuffer(READ_FRAMEBUFFER, read_framebuffer)
        gl.glDeleteFramebuffers(1, byref(framebuffer))
        self._clear_errors()
        return tuple(pixel)

    def _texture_parameters(self, target, index, new_values=None):
        gl = self.gl
        binding = self._get(0x84F6 if target == TEXTURE_RECTANGLE else 0x8069, 1)[0]
        gl.glBindTexture(target, index)
        for name, value in (new_values or {}).items():
            gl.glTexParameteri(target, name, value)
        values = {}
        for name, constant in TEXTURE_PARAMETERS.items():
            value = c_float(-1.)
            gl.glGetTexParameterfv(target, constant, byref(value))
            values[name] = value.value
        gl.glBindTexture(target, int(binding))
        self._clear_errors()
        return values

    def _clear_errors(self):
        for _ in range(100):
            if self.gl.glGetError() == 0:
                break

    def _get(self, constant, count):
        values = (c_double * 16)()
        self.gl.glGetDoublev(constant, values)
        return tuple(values[:count])

    def _state(self):
        gl = self.gl
        self._clear_errors()
        state = {name: self._get(*value) for name, value in STATE.items()}
        for unit in range(8):
            gl.glActiveTexture(TEXTURE0 + unit)
            for name, value in TEXTURE_UNIT_STATE.items():
                state["%s, unit %d" % (name, unit)] = self._get(*value)
        gl.glActiveTexture(int(state["ACTIVE_TEXTURE"][0]))
        self._clear_errors()
        return state

    def _compare(self, what, before, after):
        self.errors += ["%s: %s: %s -> %s" % (what, name, before[name], after[name])
                        for name in before if before[name] != after[name]]

    def _main_entry(self, action, handle, in_args, out_args):
        if action == b"OfxActionUnload":
            status = self._real_entry(action, handle, in_args, out_args)
            self._wrap_plugin()  # (the plug-in makes another OfxPlugin for the next load)
            return status
        if not self._watching or action != b"OfxImageEffectActionRender":
            return self._real_entry(action, handle, in_args, out_args)
        gl = self.gl
        context = self.current_context()
        gl.glPushAttrib(c_uint(ALL_ATTRIB_BITS))
        gl.glPushClientAttrib(c_uint(CLIENT_ALL_ATTRIB_BITS))
        gl.glMatrixMode(MODELVIEW)
        gl.glPushMatrix()
        gl.glTranslatef(c_float(1.), c_float(2.), c_float(3.))
        gl.glMatrixMode(TEXTURE_MATRIX_MODE)
        textures = (c_uint * 2)()
        gl.glGenTextures(2, textures)
        for unit, texture in ((0, textures[0]), (3, textures[1])):  # (unit 3 stays active)
            gl.glActiveTexture(TEXTURE0 + unit)
            gl.glBindTexture(TEXTURE_2D, texture)
        gl.glPixelStorei(UNPACK_ROW_LENGTH, 77)
        gl.glPixelStorei(UNPACK_ALIGNMENT, 2)
        gl.glClearColor(c_float(0.1), c_float(0.2), c_float(0.3), c_float(0.4))
        gl.glEnable(BLEND)
        gl.glEnable(SCISSOR_TEST)
        gl.glScissor(3, 3, 5, 5)
        before = self._state()
        status = self._real_entry(action, handle, in_args, out_args)
        if self.current_context() != context:
            self.errors.append("the current context changed")
            return status
        self._compare("render", before, self._state())
        self.renders += 1
        gl.glDeleteTextures(2, textures)
        gl.glMatrixMode(MODELVIEW)
        gl.glPopMatrix()
        gl.glPopClientAttrib()
        gl.glPopAttrib()
        self._clear_errors()
        return status
