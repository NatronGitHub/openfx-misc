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
- an input that a user selects for a channel of a tab holds at the next render, without a compilation, and a buffer that
  reads itself is an error until another input is selected;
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
            if connected:
                self.unmapped_bit_depth = "float"
                self.unmapped_components = components
            self.fetching = lambda time: True  # called for each image: False gives none

        @property
        def connected(self):
            return self.is_output or self.is_input

        def region_of_definition(self, time, view):
            if not self.is_input:
                return super().region_of_definition(time, view)
            return (0., 0., float(W), float(H))

        def get_image(self, time, view, bounds, plane="Colour"):
            if not self.is_input:
                return super().get_image(time, view, bounds, plane)
            if not self.fetching(time):
                return None
            return ofxh.ImageData(self.pixels, (0, 0, W, H))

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

        def new_clip_instance(self, desc, index):
            clip = Clip(desc.name == "iChannel0", self.components)
            if clip.is_input:
                self.input = clip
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
        edit(inst, "bufferAInput0", 4)
        assert render(ofxh, inst, gpu, compiled=False) is None
        assert "Buffer A reads Buffer A in iChannel0" in inst.error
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
