"""Shadertoy on openfx's Python host (the ofxh module): several renders and several instances in one process.

hostDemo sets the params once, before the renders, and has one instance. Here, through the ofxh module (openfx's
HostSupport Python bindings, -DOFX_PYTHON_BINDINGS=ON, on PYTHONPATH):
- an instance whose Shader Language and Source change between the renders gives the same images as new instances;
- a source with an error fails the render, and the next one too, and a good source renders again;
- a Source with a "// Language:" comment sets Shader Language when the user edits it, and another Source leaves it;
- a file with several tabs that is pasted in Source is an error that says how to load it;
- "Auto. Params" changes what the comments of the source give, and keeps the rest as the user set it, while a file gives
  the default values to what its comments don't give, as well as a preset;
- a shader gives the same image and params when it is pasted and when it is loaded;
- an input of the node that a user selects for a channel is enabled, and the channels that a macro may read are visible;
- the pixels that a shader discards are 0, not those of an earlier render;
- instances in different languages, rendered in turn, keep their own shader, also after another one is deleted;
- the first line number in the log of an error is that of the user's source, in each language;
- an input that a user selects for a channel of a tab holds at the next render, without a compilation;
- with feedback (a buffer that reads the image of the previous frame), a frame has the same pixels as in a new instance
  that renders only this one, in any order, after any change, and after an aborted render; what is kept is used, is
  limited, and is freed (see "Feedback" below);
- an extra parameter that gets another name leaves no value in the uniform that had its name;
- an OpenGL render, with a buffer or not, leaves the host's OpenGL state, and the parameters of its textures, as they were;
- an Alpha output is the shader's alpha, with 0 in the other channels of an OpenGL texture (a buffer keeps them).
Each case renders with OpenGL, and on the CPU if the plug-in can (the OSMesa Shadertoy). No reference host is needed:
the test is skipped without ofxh, an OpenGL context for it, or the plug-in.
"""

import contextlib
import glob
import os
import re
import sys

import host_gl_state
import numpy as np
import pytest

PLUGIN = "net.sf.openfx.Shadertoy"
W, H = 96, 72  # the project and iChannel0, in pixels
WEBGL1, WEBGL2 = 0, 1

ONLY1 = """void mainImage(out vec4 c, in vec2 p) { c = vec4(texture2D(iChannel0, p / iResolution.xy).rgb * 0.5, 0.25); }"""
ONLY2 = """void mainImage(out vec4 c, in vec2 p)
{
    uint n = uint(p.x) & 7u;
    c = texelFetch(iChannel0, ivec2(p), 0) * 0.5 + vec4(float(n) / 16., 0., 0., 0.);
}"""
BOTH = """void mainImage(out vec4 c, in vec2 p)
{
    c = vec4(p / iResolution.xy, texture(iChannel0, p / iResolution.xy).r, 1.);
}"""
# Buffer A is iChannel0 mirrored in x, beyond 1 and with an alpha of 3; Image reads it in iChannel1
BUFFER_A = """void mainImage(out vec4 c, in vec2 p)
{
    vec2 uv = p / iResolution.xy;
    c = vec4(texture(iChannel0, vec2(1. - uv.x, uv.y)).rgb * 4., 3.);
}"""
IMAGE_A = """void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel1, p / iResolution.xy) / 4.; }"""
ERROR = """void mainImage(out vec4 c, in vec2 p) { c = vec4(undeclaredVariable); }"""


messages = []  # what the plug-in tells the user (the persistent messages are in the instances)


@pytest.fixture(scope="module")
def host_state(request):
    """The HostGLState of the plug-in, made before the host loads it (None if it can't be made)."""
    binaries = glob.glob(os.path.join(request.config.getoption("--ofx-prefix") or "", "OFX", "Plugins",
                                      "Shadertoy.ofx.bundle", "Contents", "*", "Shadertoy.ofx"))
    return host_gl_state.HostGLState(binaries[0]) if len(binaries) == 1 and sys.platform != "win32" else None


@pytest.fixture(scope="module")
def ofxh(request, host_state):
    """ofxh, initialized with OpenGL and the plug-in's directory (skipped without one of them)."""
    ofxh = pytest.importorskip("ofxh", reason="needs openfx's ofxh module on PYTHONPATH (-DOFX_PYTHON_BINDINGS=ON)")
    prefix = request.config.getoption("--ofx-prefix")
    if not prefix:
        pytest.skip("no --ofx-prefix")
    if not ofxh.build_config["OFX_HOSTSUPPORT_OPENGL"]:
        pytest.skip("ofxh was built without OpenGL (-DOFX_HOSTSUPPORT_OPENGL=ON)")
    plugins = os.path.join(prefix, "OFX", "Plugins")

    class Host(ofxh.Host):
        def message(self, message_type, message_id, text):
            print("%s: %s" % (message_type, text))
            messages.append(text)

    ofxh.init(Host(), [plugins], use_env_path=False, opengl=True)
    context = ofxh.opengl_context()
    if not context or "error" in context:
        ofxh.shutdown()
        pytest.skip("no OpenGL context: %s" % context)
    if ofxh.get_plugin(PLUGIN) is None:
        ofxh.shutdown()
        pytest.skip("%s is not in %s" % (PLUGIN, plugins))
    yield ofxh
    ofxh.shutdown()


@pytest.fixture
def new_instance(ofxh):
    """A function that makes an instance with an image on iChannel0; the instances are closed after the test."""
    image = np.random.default_rng(1).random((H // 8, W // 8, 4), dtype=np.float32)
    image = np.ascontiguousarray(image.repeat(8, axis=0).repeat(8, axis=1))

    class Clip(ofxh.ClipInstance):
        def __init__(self, connected, components):
            super().__init__()
            self.is_input = connected
            self.pixels = image if components == "rgba" else image[:, :, 3:].copy()
            self.gain = None  # a function of the time that multiplies the pixels
            self.rod = lambda time: (0., 0., float(W), float(H))
            self.times = []  # of the images that were read
            self.region = None  # the region of interest of the render, if its host crops the images to it
            self.fetching = lambda time: True  # called for each image: False gives none
            self.measuring = lambda time: None  # called for each region of definition of Output
            if connected:
                self.unmapped_bit_depth = "float"
                self.unmapped_components = components

        @property
        def connected(self):
            return self.is_output or self.is_input

        def region_of_definition(self, time, view):
            if not self.is_input:
                self.measuring(time)
                return super().region_of_definition(time, view)
            return self.rod(time)

        def get_image(self, time, view, bounds, plane="Colour"):
            if not self.is_input:
                return super().get_image(time, view, bounds, plane)
            self.times.append(time)
            if not self.fetching(time):
                return None
            pixels = self.pixels if self.gain is None else np.ascontiguousarray(self.pixels * np.float32(self.gain(time)))
            if self.region is None:
                return ofxh.ImageData(pixels, (0, 0, W, H))
            rod = self.rod(time)
            x1, y1 = (int(max(a, b)) for a, b in zip(rod[:2], self.region[:2]))
            x2, y2 = (int(min(a, b)) for a, b in zip(rod[2:], self.region[2:]))
            return ofxh.ImageData(np.ascontiguousarray(pixels[y1:y2, x1:x2]), (x1, y1, x2, y2)) if x1 < x2 and y1 < y2 else None

    class IgnoredParam(ofxh.Param):
        """A param that the plug-in can't set: its instanceChanged action isn't called."""
        def __init__(self):
            super().__init__()
            self.sets = 0  # the number of times that the plug-in tried

        def get(self, time):
            return self.initial

        def set(self, value, time=None):
            self.sets += 1
            raise ofxh.OfxError(ofxh.Stat.ReplyDefault)

    class Instance(ofxh.ImageEffectInstance):
        def __init__(self, components, ignored):
            super().__init__()
            self.components = components  # of iChannel0
            self.ignored = ignored  # the names of the params that the plug-in can't set
            self.project_size = self.project_extent = (W, H)
            self.project_pixel_aspect_ratio = 1.
            self.error = None  # the persistent message
            self.input = None  # the clip of iChannel0
            self.output = None

        def new_clip_instance(self, desc, index):
            clip = Clip(desc.name == "iChannel0", self.components)
            if clip.is_input:
                self.input = clip
            elif desc.name == "Output":
                self.output = clip
            return clip

        def new_param(self, desc):
            return IgnoredParam() if desc.name in self.ignored else None

        def persistent_message(self, message_type, message_id, text):
            self.error = text

        def clear_persistent_message(self):
            self.error = None

    instances = []

    def new(components="rgba", ignored=()):
        inst = ofxh.create_instance(ofxh.get_plugin(PLUGIN), "general", Instance(components, ignored))
        instances.append(inst)
        check(ofxh, inst.create_instance_action())
        check(ofxh, inst.get_clip_preferences_action())
        return inst

    yield new
    for inst in instances:
        inst.close()


def check(ofxh, status):
    assert status in (ofxh.Stat.OK, ofxh.Stat.ReplyDefault)


def edit(inst, name, value):
    """What a host does for a user edit of a param."""
    inst.set_param(name, value)
    inst.param_changed_action(name)


def render(ofxh, inst, gpu, source=None, language=None, compiled=True):
    """Set the source and the language, compile, and render: the image, or None for a failed render."""
    if source is not None:
        edit(inst, "imageShaderSource", source)
    if language is not None:
        edit(inst, "shaderLanguage", language)
    if compiled:
        inst.press("imageShaderCompile")
    check(ofxh, inst.begin_sequence_render_action(0., 0., opengl=gpu))
    status, planes = inst.render_action(0., (0, 0, W, H), opengl=gpu)
    check(ofxh, inst.end_sequence_render_action(0., 0., opengl=gpu))
    return np.array(planes["Colour"].pixels) if status == ofxh.Stat.OK else None


@pytest.fixture
def renderers(new_instance):
    """The values of gpu for render(): OpenGL, and the CPU if the plug-in has its CPU renderer (OSMesa)."""
    return [True, False] if new_instance().can_render_on_cpu() else [True]


def test_switch_language(ofxh, new_instance, renderers):
    shaders = [(ONLY1, WEBGL1), (ONLY2, WEBGL2), (BOTH, WEBGL1), (BOTH, WEBGL2)]
    for gpu in renderers:
        expected = [render(ofxh, new_instance(), gpu, *shader) for shader in shaders]
        assert all(image is not None for image in expected)
        np.testing.assert_allclose(expected[2], expected[3], atol=1e-5)
        inst = new_instance()
        for i in (0, 1, 3, 2, 1, 1, 0):
            np.testing.assert_array_equal(render(ofxh, inst, gpu, *shaders[i]), expected[i])


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_error_then_good_source(ofxh, new_instance, renderers, language):
    for gpu in renderers:
        inst = new_instance()
        for source in (ERROR, None):  # (None: the same source again)
            assert render(ofxh, inst, gpu, source, language) is None
            assert inst.error
        assert render(ofxh, inst, gpu, BOTH) is not None
        assert not inst.error


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_error_line(ofxh, new_instance, renderers, language):
    # every driver writes the number of the source string, 0, then the line: "0:3:", "0(3)", "0:3("
    for gpu in renderers:
        messages.clear()
        assert render(ofxh, new_instance(), gpu, "// line 1\n\n" + ERROR, language) is None
        lines = re.findall(r"\b0[:(](\d+)", "\n".join(messages))
        assert lines and lines[0] == "3", messages


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_buffer_inputs(ofxh, new_instance, renderers, language):
    for gpu in renderers:
        reference = new_instance()
        edit(reference, "mipmap0", 0)
        mirrored = render(ofxh, reference, gpu, BUFFER_A.replace("4., 3.", "1., 0.75"), language)
        inst = new_instance()
        edit(inst, "bufferASource", BUFFER_A)
        edit(inst, "bufferAFilter0", 0)
        edit(inst, "inputSource1", 4)  # Buffer A
        edit(inst, "mipmap1", 0)
        np.testing.assert_allclose(render(ofxh, inst, gpu, IMAGE_A, language), mirrored, atol=1e-6)
        edit(inst, "bufferAInput0", 4)  # itself: black before the first frame
        assert (render(ofxh, inst, gpu, compiled=False) == (0., 0., 0., 0.75)).all()
        edit(inst, "bufferAInput0", 2)  # (not connected: black)
        image = render(ofxh, inst, gpu, compiled=False)
        assert not inst.error
        assert (image == (0., 0., 0., 0.75)).all()
        edit(inst, "bufferAInput0", 0)
        np.testing.assert_allclose(render(ofxh, inst, gpu, compiled=False), mirrored, atol=1e-6)
        edit(inst, "bufferASource", ERROR)
        assert render(ofxh, inst, gpu) is None
        assert inst.error.startswith("Buffer A: ")
        edit(inst, "bufferASource", "")
        assert (render(ofxh, inst, gpu) == (0., 0., 0., 0.25)).all()  # (no buffer: black and opaque)


def test_pasted_file(ofxh, new_instance, renderers):
    # the lines that separate the tabs of a file are comments in a source: the two mainImage() are an error, which says so
    for gpu in renderers:
        inst = new_instance()
        assert render(ofxh, inst, gpu, f"// Tab: Buffer A\n{BUFFER_A}\n// Tab: Image\n{IMAGE_A}", WEBGL2) is None
        assert "Load from File" in inst.error


def auto_params(ofxh, inst, gpu):
    """Press Auto. Params, and render: the image."""
    inst.press("autoParams")
    assert render(ofxh, inst, gpu, compiled=False) is not None
    inst.press("autoParams")  # (the second click of the hosts that set no params in a render)
    return render(ofxh, inst, gpu, compiled=False)


CHANNEL_PARAMS = ("inputSource1", "mipmap1", "wrap1", "bufferAInput0", "bufferAFilter0", "bufferAWrap0", "inputLabel0")


def test_auto_params_and_files(ofxh, new_instance, renderers, tmp_path):
    for gpu in renderers:
        inst = new_instance()
        edit(inst, "bufferASource", BUFFER_A)
        by_hand = (4, 0, 2, 0, 0, 1, "Front")
        for name, value in zip(CHANNEL_PARAMS, by_hand):
            edit(inst, name, value)
        expected = render(ofxh, inst, gpu, IMAGE_A, WEBGL2)
        # Regression: a channel without a comment was disconnected from its buffer, which gave another image
        np.testing.assert_array_equal(auto_params(ofxh, inst, gpu), expected)
        assert tuple(inst.get_param(name) for name in CHANNEL_PARAMS) == by_hand
        # a comment changes what it gives, and no more; without a space too, and that of the tab before that of Common
        edit(inst, "commonSource", "// iChannel0: iChannel3, wrap=repeat")
        edit(inst, "bufferASource", "//iChannel0: Back, filter=mipmap\n" + BUFFER_A)
        auto_params(ofxh, inst, gpu)
        assert tuple(inst.get_param(name) for name in CHANNEL_PARAMS) == (4, 0, 2, 0, 2, 1, "Back")
        # the name of a buffer that has no source is a label
        edit(inst, "imageShaderSource", "// iChannel1: Buffer B, filter=linear\n" + IMAGE_A)
        auto_params(ofxh, inst, gpu)
        assert [inst.get_param(name) for name in ("inputSource1", "mipmap1")] == [4, 1]
        # a file is another shader: its comments, and the default values; loaded again, it keeps what was set by hand
        path = tmp_path / "shader.glsl"
        path.write_text(f"// Tab: Buffer A\n// iChannel0: iChannel0, wrap=mirror\n{BUFFER_A}\n// Tab: Image\n{IMAGE_A}")
        edit(inst, "imageShaderFileName", str(path))
        assert tuple(inst.get_param(name) for name in CHANNEL_PARAMS) == (1, 2, 0, 0, 1, 2, "")
        edit(inst, "inputSource1", 4)
        inst.press("imageShaderReload")
        assert inst.get_param("inputSource1") == 4
        # Regression: a channel stayed on a buffer that the file no longer has, and was black
        path.write_text(IMAGE_A)
        inst.press("imageShaderReload")
        assert tuple(inst.get_param(name) for name in CHANNEL_PARAMS[:3]) == (1, 2, 0)
        # a label is there as soon as the file is loaded, without a compilation
        path.write_text("// iChannel0: Front\n" + BOTH)
        edit(inst, "imageShaderFileName", str(path))
        assert inst.get_param("inputLabel0") == "Front"


def test_pasted_like_loaded(ofxh, new_instance, renderers, tmp_path):
    # Regression: a pasted comment that named a buffer left the filter and the wrap mode of the input of the node
    image = "// iChannel1: Buffer A\n" + IMAGE_A.replace("p / iResolution.xy", "p / iResolution.xy * 1.2 - 0.1")
    path = tmp_path / "shader.glsl"
    path.write_text(f"// Tab: Buffer A\n{BUFFER_A}\n// Tab: Image\n{image}")
    for gpu in renderers:
        loaded, pasted = new_instance(), new_instance()
        edit(loaded, "imageShaderFileName", str(path))
        edit(pasted, "imageShaderSource", image)
        auto_params(ofxh, pasted, gpu)
        assert pasted.get_param("inputLabel1") == "Buffer A"  # (it has no source yet)
        edit(pasted, "bufferASource", BUFFER_A)
        np.testing.assert_array_equal(auto_params(ofxh, pasted, gpu), render(ofxh, loaded, gpu))
        for inst in (loaded, pasted):
            assert [inst.get_param(name) for name in ("inputSource1", "mipmap1", "wrap1", "inputLabel1")] == [4, 1, 1, ""]
            # the channel reads this buffer now: what is set by hand stays
            edit(inst, "mipmap1", 0)
            edit(inst, "wrap1", 2)
            inst.press("autoParams")
            if inst is loaded:
                inst.press("imageShaderReload")
            assert [inst.get_param(name) for name in ("inputSource1", "mipmap1", "wrap1")] == [4, 0, 2]


def test_preset_replaces_params_set_by_hand(ofxh, new_instance, renderers):
    for gpu in renderers:
        images = []
        for by_hand in (False, True):
            inst = new_instance()
            if by_hand:
                edit(inst, "bufferASource", BUFFER_A)
                for name, value in zip(CHANNEL_PARAMS, (4, 0, 2, 0, 0, 1, "Front")):
                    edit(inst, name, value)
            edit(inst, "imageShaderPreset", 1)
            values = [inst.get_param(name) for name in ("bufferASource", "imageShaderSource") + CHANNEL_PARAMS]
            images.append((values, render(ofxh, inst, gpu, compiled=False)))
        assert images[0][0] == images[1][0] and images[1][0][0] == ""
        np.testing.assert_array_equal(images[0][1], images[1][1])


def test_renamed_param(ofxh, new_instance, renderers):
    # a uniform that has no param any more is 0, as in a new instance (it kept the last value of the param)
    for gpu in renderers:
        inst = new_instance()
        for name, value in (("paramCount", 1), ("paramType0", 3), ("paramName0", "gain"), ("paramValueFloat0", 0.5)):
            edit(inst, name, value)
        source = "uniform float gain;\nvoid mainImage(out vec4 c, in vec2 p) { c = vec4(gain); }"
        assert (render(ofxh, inst, gpu, source, WEBGL2) == 0.5).all()
        edit(inst, "paramName0", "other")
        assert (render(ofxh, inst, gpu, compiled=False) == 0.).all()
        edit(inst, "paramName0", "gain")
        assert (render(ofxh, inst, gpu, compiled=False) == 0.5).all()


def test_input_by_hand_is_enabled(ofxh, new_instance, renderers):
    # Regression: Auto. Params disables the inputs that the shader doesn't read, and selecting one later gave a black image
    for gpu in renderers:
        inst = new_instance()
        edit(inst, "mipmap0", 0)
        expected = render(ofxh, inst, gpu, BOTH, WEBGL2)
        edit(inst, "bufferASource", BUFFER_A.replace("iChannel0", "iChannel2"))
        edit(inst, "imageShaderSource", "// iChannel0: Buffer A\n" + BOTH)
        auto_params(ofxh, inst, gpu)
        assert not inst.get_param("inputEnable0")
        edit(inst, "inputSource0", 0)
        assert inst.get_param("inputEnable0")
        np.testing.assert_array_equal(render(ofxh, inst, gpu, compiled=False), expected)


def test_macro_channels_are_visible(ofxh, new_instance):
    # a macro may make the name of a channel, which is then not in the source
    inst = new_instance()
    for source, visible in (("", [False] * 4), (BUFFER_A, [True, False, False, False]),
                            ("#define T(n, p) texture(iChannel##n, p)\n" + BUFFER_A, [True] * 4)):
        edit(inst, "bufferASource", source)
        assert [not inst.param_props(f"bufferAInput{i}")["OfxParamPropSecret"][0] for i in range(4)] == visible


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
@pytest.mark.parametrize("buffer", [False, True])
def test_discarded_pixels(ofxh, new_instance, renderers, language, buffer):
    color = "void mainImage(out vec4 c, in vec2 p) { %sc = vec4(0.5); }"
    for gpu in renderers:
        inst = new_instance()
        name = "bufferASource" if buffer else "imageShaderSource"
        if buffer:
            edit(inst, "imageShaderSource", IMAGE_A.replace(" / 4.", ""))
            edit(inst, "inputSource1", 4)
            edit(inst, "mipmap1", 0)
        edit(inst, name, color % "")
        assert (render(ofxh, inst, gpu, language=language) == 0.5).all()
        edit(inst, name, color % "if (p.x < 48.) { discard; } ")
        image = render(ofxh, inst, gpu)
        assert (image[:, :48] == 0.).all() and (image[:, 48:] == 0.5).all()


def test_language_comment(ofxh, new_instance):
    inst = new_instance()
    for comment, language in (("", WEBGL1), ("// Language: WebGL 2", WEBGL2), ("", WEBGL2),
                              ("// Language: WebGL 1", WEBGL1), ("//Language:webgl2", WEBGL2),
                              ("// language: WebGL 1.0", WEBGL1), ("// Language: WebGL 2 (GLSL ES 3.00)", WEBGL2),
                              ("// Language: GLSL 1", WEBGL2), ("// Language: WebGL 10", WEBGL2)):
        for source in (comment + "\n" + BOTH, BOTH + "\n" + comment):
            edit(inst, "imageShaderSource", source)
            assert inst.get_param("shaderLanguage") == language, comment


@pytest.mark.parametrize("source", [BOTH, IMAGE_A], ids=["Image", "buffer"])
@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_host_state(ofxh, host_state, new_instance, language, source):
    if host_state is None:
        pytest.skip("no access to the host's OpenGL state here")
    inst, other = new_instance(), new_instance()
    if source == IMAGE_A:
        edit(inst, "bufferASource", BUFFER_A)
        edit(inst, "inputSource1", 4)
    different = (ONLY1, WEBGL1) if language == WEBGL1 else (ONLY2, WEBGL2)
    for input_filter in range(4):  # nearest, linear, mipmap, anisotropic
        edit(inst, "mipmap0", input_filter)
        edit(inst, "bufferAFilter0", input_filter)
        expected = render(ofxh, inst, True, source, language)
        # another image in the textures that the host uses again: a render that draws nothing must not pass
        assert not np.array_equal(render(ofxh, other, True, *different), expected)
        with host_state.watch():
            image = render(ofxh, inst, True)
        assert host_state.renders == 1 and host_state.textures == 2  # (iChannel0 and the output)
        assert not host_state.errors
        np.testing.assert_array_equal(image, expected)
    with host_state.watch():
        assert render(ofxh, inst, True, ERROR, language) is None
    assert host_state.renders == 1 and not host_state.errors


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
@pytest.mark.parametrize("buffer", [False, True])
def test_alpha_output(ofxh, host_state, new_instance, renderers, language, buffer):
    color = "void mainImage(out vec4 c, in vec2 p) { c = vec4(0.125, 0.25, 0.5, 0.75); }"
    for gpu in renderers:
        for components, expected in (("alpha", (0., 0., 0., 0.75)), ("rgba", (0.125, 0.25, 0.5, 0.75))):
            inst = new_instance(components)
            if buffer:  # (Image moves the channels of Buffer A, so that the alpha is its red)
                edit(inst, "bufferASource", color.replace("0.125, 0.25, 0.5, 0.75", "0.75, 0.125, 0.25, 0.5"))
                edit(inst, "inputSource1", 4)
            source = "void mainImage(out vec4 c, in vec2 p) { c = texture(iChannel1, p / iResolution.xy).gbar; }"
            with host_state.watch() if host_state else contextlib.nullcontext():
                image = render(ofxh, inst, gpu, source if buffer else color, language)
            np.testing.assert_allclose(image[0, 0], expected[3:] if components == "alpha" else expected, atol=1e-6)
            if gpu and host_state:
                assert host_state.pixel == pytest.approx(expected, abs=1e-6)


def test_instances_in_turn(ofxh, new_instance, renderers):
    shaders = [(ONLY1, WEBGL1), (ONLY2, WEBGL2), (BOTH, WEBGL2)]
    for gpu in renderers:
        expected = [render(ofxh, new_instance(), gpu, *shader) for shader in shaders]
        instances = [new_instance() for _ in shaders]
        for inst, shader in zip(instances, shaders):
            render(ofxh, inst, gpu, *shader)
        for i in (0, 1, 2, 1, 0):
            np.testing.assert_array_equal(render(ofxh, instances[i], gpu), expected[i])
        instances[1].close()
        for i in (2, 0):
            np.testing.assert_array_equal(render(ofxh, instances[i], gpu), expected[i])


def test_no_input_image(ofxh, new_instance, renderers):
    # an input is connected, and has no image at this time: its channel is black, as without an input
    source = "void mainImage(out vec4 c, in vec2 p) { c = vec4(texture(iChannel0, p / iResolution.xy).rgb, 0.) + 0.25; }"
    for gpu in renderers:
        inst = new_instance()
        inst.input.fetching = lambda time: False
        assert (render(ofxh, inst, gpu, source, WEBGL2) == 0.25).all()


def test_auto_params_compiles_once(ofxh, new_instance, renderers):
    # in a host that sets no param in a render, a render after Auto. Params tells once that it found the params of the shader
    for gpu in renderers:
        inst = new_instance(ignored=("imageShaderParamsUpdated",))
        render(ofxh, inst, gpu, ONLY2, WEBGL2)
        inst.press("autoParams")
        for _ in range(3):
            assert render(ofxh, inst, gpu, compiled=False) is not None
        assert inst.param("imageShaderParamsUpdated").sets == 1


# Feedback: a buffer that reads itself or a later buffer reads the image of the previous frame

# Chaotic enough that a frame computed from a wrong one differs; the param "gain", and iFrame, change each frame
FEEDBACK_A = """uniform float gain;
void mainImage(out vec4 c, in vec2 p)
{
    vec4 previous = texture2D(iChannel0, p / iResolution.xy);
    c = fract(previous * 1.7 + vec4(0.1, 0.2, 0.3, 0.4) * (gain + float(iFrame)) + p.xyxy / iResolution.xyxy);
}"""
# The same, outside the image too (the wrap mode) and between the pixels (the filter), with the other values that a frame reads
ALL_A = """uniform float gain;
void mainImage(out vec4 c, in vec2 p)
{
    vec4 previous = texture(iChannel0, p / iResolution.xy * 1.2 - 0.1);
    vec4 values = vec4(iMouse.x + iDate.w, iTime, iChannelResolution[1].x, gain + float(iFrame));
    c = fract(previous * 1.7 + vec4(0.1, 0.2, 0.3, 0.4) * values + 0.37 * values.wxyz + p.xyxy / iResolution.xyxy);
}"""
COUNT_A = """void mainImage(out vec4 c, in vec2 p) { c = texture2D(iChannel0, p / iResolution.xy) + vec4(1., iTime, iMouse.x, 0.25); }"""
SHOW = """void mainImage(out vec4 c, in vec2 p) { c = texture2D(iChannel1, p / iResolution.xy); }"""
BUFFERS = {"A": 4, "B": 5, "C": 6, "D": 7}  # the options of the "Input" params


def set_shader(inst, language, image, channels, buffers, gain=0.5):
    """Set the sources (GLSL 1.20 or 3.30), and what the channels read: {param of the tab and channel: input}."""
    def source(text):
        return text.replace("texture2D(", "texture(") if language == WEBGL2 else text

    edit(inst, "shaderLanguage", language)
    edit(inst, "paramCount", 1)
    edit(inst, "paramType0", 3)
    edit(inst, "paramName0", "gain")
    edit(inst, "paramValueFloat0", gain)
    edit(inst, "imageShaderSource", source(image))
    for tab, text in buffers.items():
        edit(inst, f"buffer{tab}Source", source(text))
    for name, value in channels.items():
        edit(inst, name, value)
        tab = name.replace("Input", "Filter") if name.startswith("buffer") else name.replace("inputSource", "mipmap")
        edit(inst, tab, 0)  # nearest
    inst.press("imageShaderCompile")


def set_feedback(inst, language=WEBGL2, buffer=FEEDBACK_A, gain=0.5):
    """Buffer A reads itself, and Image shows it."""
    set_shader(inst, language, SHOW, {"bufferAInput0": BUFFERS["A"], "inputSource1": BUFFERS["A"]}, {"A": buffer}, gain)


def frame(ofxh, inst, gpu, time, scale=1., window=None, sequence=None):
    """Render a frame: the image, or None for a failed render. Its sequence is this frame, as a viewer does, or the caller's."""
    window = window or (0, 0, int(W * scale), int(H * scale))
    options = {"render_scale": (scale, scale), "opengl": gpu}
    if sequence is None:
        check(ofxh, inst.begin_sequence_render_action(time, time, **options))
    status, planes = inst.render_action(time, window, **options)
    if sequence is None:
        check(ofxh, inst.end_sequence_render_action(time, time, **options))
    return np.array(planes["Colour"].pixels) if status == ofxh.Stat.OK and planes else None


def assert_frames(ofxh, inst, gpu, times, references, **options):
    for time in times:
        image = frame(ofxh, inst, gpu, time, **options)
        assert image is not None, (time, inst.error)
        np.testing.assert_array_equal(image, references[time], err_msg=f"frame {time}")


def new_frames(ofxh, new_instance, gpu, times, setup=set_feedback, **options):
    """Each frame in a new instance, which replays all the frames before it."""
    images = {}
    for time in times:
        inst = new_instance()
        setup(inst)
        images[time] = frame(ofxh, inst, gpu, time, **options)
        assert images[time] is not None, inst.error
    return images


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_feedback_count(ofxh, new_instance, renderers, language):
    # the number of frames, and the sums of iTime, of iMouse at each frame, and of alpha; then another Start Frame
    for gpu in renderers:
        inst = new_instance()
        set_feedback(inst, language, COUNT_A)
        edit(inst, "mouseParams", True)
        inst.set_param("mousePosition", (0., 0.), time=0.)
        inst.set_param("mousePosition", (10., 0.), time=10.)
        for start in (0, -2, 3):
            edit(inst, "startFrame", start)
            for time in (start, start + 1, start + 7, start + 4):
                count = time - start + 1
                mouse = sum(min(max(t, 0), 10) for t in range(start, time + 1))
                value = (count, sum(range(count)) / inst.frame_rate, mouse, count / 4)
                np.testing.assert_allclose(frame(ofxh, inst, gpu, time)[5, 7], value, rtol=1e-5, atol=1e-5)
            assert (frame(ofxh, inst, gpu, start - 1) == 0.).all()  # transparent black before Start Frame
            assert (frame(ofxh, inst, gpu, start - 0.5) == 0.).all()


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
@pytest.mark.parametrize("mipmap", [False, True])
def test_feedback_order(ofxh, new_instance, renderers, language, mipmap):
    # forward, backward, jumps, twice the same, and a shuffled order
    def setup(inst):
        set_feedback(inst, language, FEEDBACK_A.replace("iResolution.xy);", "iResolution.xy, 2.);") if mipmap else FEEDBACK_A)
        edit(inst, "bufferAFilter0", 2 if mipmap else 0)

    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, range(12), setup)
        assert len({image.tobytes() for image in references.values()}) == 12
        inst = new_instance()
        setup(inst)
        shuffled = [int(n) for n in np.random.default_rng(2).permutation(12)]
        for times in (range(12), range(11, -1, -1), (0, 11, 3, 3, 9, 2), shuffled):
            assert_frames(ofxh, inst, gpu, times, references)


def test_feedback_between_frames(ofxh, new_instance, renderers):
    # Image at a time between two frames shows the buffers of the first one
    for gpu in renderers:
        inst = new_instance()
        set_feedback(inst)
        np.testing.assert_array_equal(frame(ofxh, inst, gpu, 4.5), frame(ofxh, inst, gpu, 4))


# (each buffer adds to what it reads: the values of the frames are easy to compute)
ADD1 = "void mainImage(out vec4 c, in vec2 p) { c = texture2D(iChannel0, p / iResolution.xy) + 1.; }"
TWICE = "void mainImage(out vec4 c, in vec2 p) { c = texture2D(iChannel0, p / iResolution.xy) * 2.; }"


@pytest.mark.parametrize("channels, buffers, image, values", [
    # A reads B's previous image, and B reads A
    ({"bufferAInput0": "B", "bufferBInput0": "A"}, {"A": ADD1, "B": TWICE}, "B", (2., 6., 14., 30.)),
    # the same, and Image shows A: B is used only by the next frame
    ({"bufferAInput0": "B", "bufferBInput0": "A"}, {"A": ADD1, "B": TWICE}, "A", (1., 3., 7., 15.)),
    # A reads D's previous image, D reads C's image, C reads A's: a delay line, whose frame is one
    ({"bufferAInput0": "D", "bufferCInput0": "A", "bufferDInput0": "C"}, {"A": ADD1, "C": ADD1, "D": ADD1}, "D",
     (3., 6., 9., 12.)),
    # each reads the previous image of the next one: a change goes through one buffer at each frame
    ({"bufferAInput0": "B", "bufferBInput0": "C", "bufferCInput0": "C"}, {"A": TWICE, "B": TWICE, "C": ADD1}, "A",
     (0., 0., 4., 8.)),
], ids=["A-B", "A-B, A shown", "A-D-C", "shift"])
def test_feedback_between_buffers(ofxh, new_instance, renderers, channels, buffers, image, values):
    for gpu in renderers:
        inst = new_instance()
        channels = {name: BUFFERS[buffer] if isinstance(buffer, str) else buffer for name, buffer in channels.items()}
        set_shader(inst, WEBGL2, SHOW, {**channels, "inputSource1": BUFFERS[image]}, buffers)
        for time in (0, 1, 2, 3, 1, 3):
            assert (frame(ofxh, inst, gpu, time) == values[time]).all(), time


def test_feedback_changes(ofxh, new_instance, renderers):
    # what the frames depend on changes after frame 6: each image is that of a new instance with these values
    def moving(inst):  # not at the time of the render, but before it
        inst.set_param("paramValueFloat0", 0.5, time=2.)
        inst.set_param("paramValueFloat0", 1.25, time=3.)
        inst.set_param("paramValueFloat0", 0.5, time=4.)

    def other_source(inst):
        edit(inst, "bufferASource", ALL_A.replace("1.7", "1.3"))
        inst.press("imageShaderCompile")

    changes = {
        "a param": lambda inst: edit(inst, "paramValueFloat0", 0.75),
        "a param, without a notification": lambda inst: inst.set_param("paramValueFloat0", 0.25),
        "its keys before this frame": moving,
        "the source": other_source,
        "the wrap mode": lambda inst: edit(inst, "bufferAWrap0", 0),
        "the filter": lambda inst: edit(inst, "bufferAFilter0", 1),
        "the mouse": lambda inst: inst.set_param("mousePosition", (3., 0.)),
        "the date": lambda inst: inst.set_param("startDate", (2026., 1., 1., 7.5)),
        "the frame rate": lambda inst: setattr(inst, "frame_rate", 30.),
        "the size of an input that is not read": lambda inst: setattr(inst.input, "rod", lambda time: (0., 0., 40., 64.)),
        "an input that is not read is disconnected": lambda inst: setattr(inst.input, "is_input", False),
        "Start Frame": lambda inst: edit(inst, "startFrame", 2),
        "the name of the param": lambda inst: edit(inst, "paramName0", "other"),
        "the language": lambda inst: (edit(inst, "shaderLanguage", WEBGL1),
                                      edit(inst, "bufferASource", ALL_A.replace("texture(", "texture2D(")),
                                      edit(inst, "imageShaderSource", SHOW),
                                      inst.press("imageShaderCompile")),
    }
    for gpu in renderers:
        for name, change in changes.items():
            def start(inst):  # (iChannel1 of Buffer A is the input iChannel0, of which it reads the size)
                set_feedback(inst, buffer=ALL_A)
                edit(inst, "bufferAInput1", 0)
                edit(inst, "mouseParams", True)

            def setup(inst):
                start(inst)
                change(inst)

            inst = new_instance()
            start(inst)
            before = {time: frame(ofxh, inst, gpu, time) for time in range(7)}
            change(inst)
            references = new_frames(ofxh, new_instance, gpu, (6, 7), setup)
            if name != "the language":  # (the same image)
                assert (references[6] != before[6]).any(), name
            print(name)
            assert_frames(ofxh, inst, gpu, (6, 7), references)


def test_feedback_change_and_back(ofxh, new_instance, renderers):
    for gpu in renderers:
        inst = new_instance()
        set_feedback(inst)
        references = {time: frame(ofxh, inst, gpu, time) for time in range(6)}
        edit(inst, "paramValueFloat0", 2.)
        assert (frame(ofxh, inst, gpu, 5) != references[5]).any()
        edit(inst, "paramValueFloat0", 0.5)
        assert_frames(ofxh, inst, gpu, (5, 4), references)


def test_feedback_scale_and_tile(ofxh, new_instance, renderers):
    # a proxy between full-size frames, and the other way round; a tile is the same region of the whole image
    for gpu in renderers:
        full = new_frames(ofxh, new_instance, gpu, range(4, 7))
        half = new_frames(ofxh, new_instance, gpu, range(4, 7), scale=0.5)
        inst = new_instance()
        set_feedback(inst)
        for time in range(4, 7):
            assert_frames(ofxh, inst, gpu, (time,), full)
            assert_frames(ofxh, inst, gpu, (time,), half, scale=0.5)
        tile = frame(ofxh, inst, gpu, 6, window=(8, 16, 40, 48))
        np.testing.assert_array_equal(tile, full[6][16:48, 8:40])


def test_feedback_bounding_box(ofxh, new_instance, renderers):
    # iChannel0, which only gives the bounding box, grows, and then changes without the host telling it
    def setup(inst, size=8.):
        set_feedback(inst)
        edit(inst, "bbox", 4)
        inst.input.rod = lambda time: (0., 0., 32. + size * time, 32.)

    for gpu in renderers:
        for size in (8., 4.):
            def setup_size(inst):
                setup(inst, size)

            references = new_frames(ofxh, new_instance, gpu, range(5), setup_size, window=(0, 0, 32, 32))
            if size == 8.:
                inst = new_instance()
            setup(inst, size) if size == 8. else setattr(inst.input, "rod", lambda time: (0., 0., 32. + 4. * time, 32.))
            assert_frames(ofxh, inst, gpu, (4, 0, 1, 2, 3, 4, 2), references, window=(0, 0, 32, 32))


def test_feedback_instances(ofxh, new_instance, renderers):
    # instances rendered in turn, one of them without feedback, and one that is closed in the middle
    for gpu in renderers:
        gains = (0.25, 0.5, 0.75)
        references = [new_frames(ofxh, new_instance, gpu, range(5), lambda inst: set_feedback(inst, gain=gain)) for gain in gains]
        instances = [new_instance() for _ in gains]
        for inst, gain in zip(instances, gains):
            set_feedback(inst, gain=gain)
        other = new_instance()
        plain = render(ofxh, other, gpu, ONLY2, WEBGL2)
        for time in range(5):
            for inst, images in zip(instances, references):
                assert_frames(ofxh, inst, gpu, (time,), images)
            np.testing.assert_array_equal(render(ofxh, other, gpu), plain)
            if time == 2:
                instances.pop(0).close()
                references.pop(0)


# Buffer A adds iChannel0 to its previous image
INPUT_A = """void mainImage(out vec4 c, in vec2 p)
{
    vec2 uv = p / iResolution.xy;
    c = texture(iChannel0, uv) * 0.5 + texture(iChannel1, uv);
}"""


def set_input_feedback(inst):
    set_shader(inst, WEBGL2, SHOW, {"bufferAInput0": 0, "bufferAInput1": BUFFERS["A"], "inputSource1": BUFFERS["A"]}, {"A": INPUT_A})
    inst.input.gain = lambda time: 1. + time


def test_feedback_input(ofxh, new_instance, renderers):
    # each frame reads the input at its own time. An input may change at any time in a viewer, which renders each frame as a
    # sequence: all its frames are read again. In a sequence of several frames, each one is read once.
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, range(6), set_input_feedback)
        inst = new_instance()
        set_input_feedback(inst)
        np.testing.assert_allclose(references[3], inst.input.pixels * 0.5 * (1. + 2. + 3. + 4.), rtol=1e-5)
        assert_frames(ofxh, inst, gpu, range(4), references)
        inst.input.gain = lambda time: 2. + 2. * time  # (the host says nothing)
        np.testing.assert_allclose(frame(ofxh, inst, gpu, 3), 2. * references[3], rtol=1e-5)
        assert_frames(ofxh, inst, gpu, (0,), {0: 2. * references[0]})
        inst.input.gain = lambda time: 1. + time
        for interactive in (False, True):
            check(ofxh, inst.begin_sequence_render_action(0., 5., interactive=interactive, opengl=gpu))
            inst.input.times.clear()
            assert_frames(ofxh, inst, gpu, range(6), references, sequence=True)
            replayed = set(inst.input.times[-3:]) if not interactive else set(inst.input.times[-7:])
            assert replayed == ({4., 5.} if not interactive else {0., 1., 2., 3., 4., 5.})
            check(ofxh, inst.end_sequence_render_action(0., 5., opengl=gpu))


def host_frame(ofxh, inst, gpu, time):
    """A frame of the sequence of the caller, in a host that crops all the images of an input to its region of interest."""
    status, regions = inst.get_regions_of_interest_action(float(time), (0., 0., float(W), float(H)))
    check(ofxh, status)
    inst.input.region = regions["iChannel0"]
    return frame(ofxh, inst, gpu, time, sequence=True)


def test_feedback_moving_input(ofxh, new_instance, renderers):
    # a small element that moves leaves a trail: each render reads its images at all the frames, in the box of each one
    source = """void mainImage(out vec4 c, in vec2 p)
{
    vec2 q = (p - iChannelOffset[0].xy) / iChannelResolution[0].xy;
    bool inside = all(greaterThan(q, vec2(0.))) && all(lessThan(q, vec2(1.)));
    c = texture(iChannel1, p / iResolution.xy) + vec4(inside ? 1. : 0., iChannelResolution[0].xy, 0.);
}"""
    for gpu in renderers:
        for order in (range(6), (5, 2, 4)):
            inst = new_instance()
            set_shader(inst, WEBGL2, SHOW, {"bufferAInput0": 0, "bufferAInput1": BUFFERS["A"], "inputSource1": BUFFERS["A"]}, {"A": source})
            inst.input.rod = lambda time: (8. * time, 16., 8. * time + 8., 24.) if time != 3. else (0., 0., 0., 0.)  # (none at 3)
            check(ofxh, inst.begin_sequence_render_action(0., 5., opengl=gpu))
            for time in order:
                expected = np.zeros((H, W), dtype=np.float32)
                for t in range(time + 1):
                    if t != 3:
                        expected[16:24, 8 * t:8 * t + 8] = 1.
                image = host_frame(ofxh, inst, gpu, time)
                assert image is not None, inst.error
                np.testing.assert_array_equal(image[:, :, 0], expected, err_msg=f"frame {time} of {order}")
                np.testing.assert_array_equal(image[:, :, 1:3], 8. * (time + 1 - (time >= 3)))
            check(ofxh, inst.end_sequence_render_action(0., 5., opengl=gpu))


def test_feedback_missing_input(ofxh, new_instance, renderers):
    # the host gives no image at frame 3, once: the next render of the sequence doesn't go on from it
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, range(7), set_input_feedback)
        for aborts in (False, True):
            inst = new_instance()
            set_input_feedback(inst)
            failed = []

            def fetching(time):
                if time != 3. or failed:
                    return True
                failed.append(time)
                inst.aborted = aborts
                return False

            inst.input.fetching = fetching
            check(ofxh, inst.begin_sequence_render_action(0., 6., opengl=gpu))
            assert_frames(ofxh, inst, gpu, (1,), references, sequence=True)
            image = frame(ofxh, inst, gpu, 4, sequence=True)
            assert failed and (aborts or (image != references[4]).any())
            inst.aborted = False
            assert_frames(ofxh, inst, gpu, (5, 6), references, sequence=True)
            check(ofxh, inst.end_sequence_render_action(0., 6., opengl=gpu))


def test_feedback_after_another_shadertoy(ofxh, new_instance, renderers):
    # the host renders another Shadertoy node when this one reads its input, in the same thread
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, (4,), set_input_feedback)
        before = new_instance()
        render(ofxh, before, gpu, ONLY2, WEBGL2)
        inst = new_instance()
        set_input_feedback(inst)
        inst.input.fetching = lambda time: render(ofxh, before, gpu, compiled=False) is not None
        assert_frames(ofxh, inst, gpu, (4,), references)


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_feedback_host_state(ofxh, host_state, new_instance, language):
    # a replay, whose frames each read an image of the host, then Image alone, then an error before any render
    if host_state is None:
        pytest.skip("no access to the host's OpenGL state here")
    inst = new_instance()
    set_shader(inst, language, SHOW, {"bufferAInput0": 0, "bufferAInput1": BUFFERS["A"], "inputSource1": BUFFERS["A"]}, {"A": INPUT_A})
    edit(inst, "bufferAFilter0", 2)  # mipmaps
    expected = frame(ofxh, inst, True, 3)
    check(ofxh, inst.begin_sequence_render_action(3., 3., opengl=True))
    for textures in (6, 2):  # (the output, iChannel0 for Image, and for the frames 0 to 3)
        with host_state.watch():
            image = frame(ofxh, inst, True, 3, sequence=True)
        assert host_state.renders == 1 and host_state.textures == textures
        assert not host_state.errors
        np.testing.assert_array_equal(image, expected)
    check(ofxh, inst.end_sequence_render_action(3., 3., opengl=True))
    edit(inst, "maxReplay", 1)
    with host_state.watch():
        assert frame(ofxh, inst, True, 3) is None
    assert host_state.renders == 1 and not host_state.errors


def test_feedback_abort(ofxh, new_instance, renderers):
    # the host aborts a replay at its frame 5: the next renders are right
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, range(10), set_input_feedback)
        inst = new_instance()
        set_input_feedback(inst)

        def gain(time):
            if aborts and time == 5.:
                inst.aborted = True
            return 1. + time

        inst.input.gain = gain
        for after in (9, 5, 6, 2):
            aborts = True
            check(ofxh, inst.begin_sequence_render_action(0., 9., opengl=gpu))
            inst.input.times.clear()
            frame(ofxh, inst, gpu, 9, sequence=True)
            assert 6. not in inst.input.times
            inst.aborted = aborts = False
            assert_frames(ofxh, inst, gpu, (after,), references, sequence=True)
            check(ofxh, inst.end_sequence_render_action(0., 9., opengl=gpu))


def test_feedback_abort_batch(ofxh, new_instance, renderers):
    # the same, for a shader that reads no input: the host is asked only after several frames
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, (20, 100, 200))
        for after in (200, 100, 20):
            inst = new_instance()
            set_feedback(inst)
            measured = []

            def measuring(time):
                measured.append(time)
                inst.aborted = inst.aborted or time == 50.

            inst.output.measuring = measuring
            frame(ofxh, inst, gpu, 200)
            assert 50. in measured and 199. not in measured
            inst.output.measuring = lambda time: None
            inst.aborted = False
            assert_frames(ofxh, inst, gpu, (after,), references)


def test_max_replay(ofxh, new_instance, renderers):
    for gpu in renderers:
        references = new_frames(ofxh, new_instance, gpu, (0, 1, 2, 5, 6, 9))
        inst = new_instance()
        set_feedback(inst)
        edit(inst, "maxReplay", 3)
        assert frame(ofxh, inst, gpu, 5) is None
        for name in ("Frame 5 needs the 5 frames before it", "Max Replay is 3", "Start Frame (0)"):
            assert name in inst.error
        assert "Set Max Replay to 5 or more" in inst.error
        edit(inst, "maxReplay", 4)
        assert frame(ofxh, inst, gpu, 5) is None
        edit(inst, "maxReplay", 5)  # the advised value, for this frame
        assert_frames(ofxh, inst, gpu, (5,), references)
        edit(inst, "startFrame", 2)  # the other ones: closer, by the 2 frames that were missing, then in order
        edit(inst, "maxReplay", 3)
        assert frame(ofxh, inst, gpu, 5) is not None
        edit(inst, "startFrame", 0)
        assert_frames(ofxh, inst, gpu, (2, 5, 9), references)  # (in steps of 3 or less)
        assert not inst.error
        assert frame(ofxh, inst, gpu, 6) is None  # (frame 9 is kept, not 5)
        edit(inst, "maxReplay", 6)
        assert not inst.error
        assert_frames(ofxh, inst, gpu, (6,), references)
        edit(inst, "maxReplay", 0)
        assert frame(ofxh, inst, gpu, 1) is None
        assert_frames(ofxh, inst, gpu, (0, 1, 2), references)  # played forward, a render computes its frame only
        edit(inst, "startFrame", 7)
        assert frame(ofxh, inst, gpu, 7) is not None


def test_max_replay_input(ofxh, new_instance, renderers):
    # with an input, played forward as a viewer does, each frame needs all those before it: each advice of the message works
    for gpu in renderers:
        for start in (0, 3):
            last = start + 8

            def setup(inst):
                set_input_feedback(inst)
                edit(inst, "startFrame", start)

            references = new_frames(ofxh, new_instance, gpu, range(start, last + 1), setup)
            inst = new_instance()
            setup(inst)
            edit(inst, "maxReplay", 3)
            assert_frames(ofxh, inst, gpu, range(start, start + 4), references)
            assert frame(ofxh, inst, gpu, start + 4) is None
            for text in (f"Frame {start + 4} needs the 4 frames before it, from Start Frame ({start}), and Max Replay is 3.",
                         "A buffer reads an input of the node", "the number of frames from Start Frame to the last frame that you need"):
                assert text in inst.error
            assert "in order" not in inst.error
            for count in (last - start + 1, last - start):  # with the last frame, or without it
                edit(inst, "maxReplay", count)
                assert_frames(ofxh, inst, gpu, (last, *range(start, last + 1)), references)
            edit(inst, "maxReplay", last - start - 1)
            assert frame(ofxh, inst, gpu, last) is None
            edit(inst, "startFrame", start + 1)
            assert frame(ofxh, inst, gpu, last) is not None
            # only Image reads the input
            edit(inst, "startFrame", start)
            edit(inst, "maxReplay", 3)
            set_shader(inst, WEBGL2, INPUT_A, {"bufferAInput1": BUFFERS["A"], "inputSource0": 0, "inputSource1": BUFFERS["A"]},
                       {"A": ADD1.replace("iChannel0", "iChannel1").replace("texture2D", "texture")})
            assert all(frame(ofxh, inst, gpu, time) is not None for time in range(start, last + 1))


def test_reset_buffers(ofxh, new_instance, renderers):
    for gpu in renderers:
        inst = new_instance()
        set_feedback(inst)
        references = {time: frame(ofxh, inst, gpu, time) for time in range(4)}
        edit(inst, "maxReplay", 0)
        assert_frames(ofxh, inst, gpu, (3,), references)
        inst.press("resetBuffers")
        assert frame(ofxh, inst, gpu, 3) is None  # (nothing is kept)
        assert_frames(ofxh, inst, gpu, range(4), references)


def test_feedback_memory(ofxh, new_instance, renderers):
    # a long play, with a bounding box that changes at each frame: a texture of each frame would be 100 MB in all
    # (the memory of the process: that of a graphics card is not in it, but that of a CPU renderer is)
    resource = pytest.importorskip("resource")  # (not on Windows)
    unit = 1 if sys.platform == "darwin" else 1024
    for gpu in renderers:
        inst = new_instance()
        set_feedback(inst)
        edit(inst, "bbox", 4)
        inst.input.rod = lambda time: (0., 0., 64. + time % 32, 64.)
        edit(inst, "maxReplay", 0)
        for time in range(1201):
            assert frame(ofxh, inst, gpu, time, window=(0, 0, 64, 64)) is not None
            if time == 200:
                before = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss * unit
        grown = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss * unit - before
        assert grown < 30e6


def test_feedback_properties(ofxh, new_instance):
    # the params are visible, and the host is asked for a sequential render and for earlier images, only with feedback
    inst = new_instance()
    names = ("startFrame", "maxReplay", "resetBuffers")

    def state():
        needed = inst.get_frames_needed_action(7.)
        return ([bool(inst.param_props(name)["OfxParamPropSecret"][0]) for name in names],
                inst.props["OfxImageEffectInstancePropSequentialRender"], needed)

    def input_range(needed):
        ranges = needed[1]["iChannel0"] if isinstance(needed, tuple) else needed["iChannel0"]
        return tuple(ranges[0]) if len(ranges) == 1 else [tuple(r) for r in ranges]

    secret, sequential, needed = state()
    assert (secret, sequential, input_range(needed)) == ([True] * 3, (0,), (7., 7.))
    set_feedback(inst)  # (its buffer doesn't read iChannel0)
    secret, sequential, needed = state()
    assert (secret, sequential, input_range(needed)) == ([False] * 3, (2,), (7., 7.))  # (1 in Natron)
    set_input_feedback(inst)
    edit(inst, "startFrame", 2)
    secret, sequential, needed = state()
    assert (secret, sequential, input_range(needed)) == ([False] * 3, (2,), (2., 7.))
    edit(inst, "maxReplay", 3)  # a render that needs more than 3 frames before its own fails
    assert input_range(state()[2]) == (4., 7.)
    assert input_range(inst.get_frames_needed_action(7.5)) == [(4., 7.), (7.5, 7.5)]
    inst.input.rod = lambda time: (time, 0., time + 1., 8.)
    assert tuple(inst.get_regions_of_interest_action(7., (0., 0., 64., 64.))[1]["iChannel0"]) == (4., 0., 8., 8.)
    edit(inst, "bufferAInput1", 3)
    secret, sequential, needed = state()
    assert (secret, sequential, input_range(needed)) == ([True] * 3, (0,), (7., 7.))
