"""Shadertoy on openfx's Python host (the ofxh module): several renders and several instances in one process.

hostDemo sets the params once, before the renders, and has one instance. Here, through the ofxh module (openfx's
HostSupport Python bindings, -DOFX_PYTHON_BINDINGS=ON, on PYTHONPATH):
- an instance whose Shader Language and Source change between the renders gives the same images as new instances;
- a source with an error fails the render, and the next one too, and a good source renders again;
- a Source with a "// Language:" comment sets Shader Language when the user edits it, and another Source leaves it;
- instances in different languages, rendered in turn, keep their own shader, also after another one is deleted;
- the first line number in the log of an error is that of the user's source, in each language;
- an OpenGL render leaves the host's OpenGL state, and the parameters of its textures, as they were.
Each case renders with OpenGL, and on the CPU if the plug-in can (the OSMesa Shadertoy). No reference host is needed:
the test is skipped without ofxh, an OpenGL context for it, or the plug-in.
"""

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
        def __init__(self, connected):
            super().__init__()
            self.is_input = connected
            if connected:
                self.unmapped_bit_depth = "float"
                self.unmapped_components = "rgba"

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
            return ofxh.ImageData(image, (0, 0, W, H))

    class Instance(ofxh.ImageEffectInstance):
        def __init__(self):
            super().__init__()
            self.project_size = self.project_extent = (W, H)
            self.project_pixel_aspect_ratio = 1.
            self.error = None  # the persistent message

        def new_clip_instance(self, desc, index):
            return Clip(desc.name == "iChannel0")

        def persistent_message(self, message_type, message_id, text):
            self.error = text

        def clear_persistent_message(self):
            self.error = None

    instances = []

    def new():
        inst = ofxh.create_instance(ofxh.get_plugin(PLUGIN), "general", Instance())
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


def render(ofxh, inst, gpu, source=None, language=None):
    """Set the source and the language, and render: the image, or None for a failed render."""
    if source is not None:
        edit(inst, "imageShaderSource", source)
    if language is not None:
        edit(inst, "shaderLanguage", language)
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


def test_language_comment(ofxh, new_instance):
    inst = new_instance()
    for comment, language in (("", WEBGL1), ("// Language: WebGL 2", WEBGL2), ("", WEBGL2),
                              ("// Language: WebGL 1", WEBGL1), ("//Language:webgl2", WEBGL2),
                              ("// language: WebGL 1.0", WEBGL1), ("// Language: WebGL 2 (GLSL ES 3.00)", WEBGL2),
                              ("// Language: GLSL 1", WEBGL2), ("// Language: WebGL 10", WEBGL2)):
        for source in (comment + "\n" + BOTH, BOTH + "\n" + comment):
            edit(inst, "imageShaderSource", source)
            assert inst.get_param("shaderLanguage") == language, comment


@pytest.mark.parametrize("language", [WEBGL1, WEBGL2])
def test_host_state(ofxh, host_state, new_instance, language):
    if host_state is None:
        pytest.skip("no access to the host's OpenGL state here")
    inst, other = new_instance(), new_instance()
    different = (ONLY1, WEBGL1) if language == WEBGL1 else (ONLY2, WEBGL2)
    for input_filter in range(4):  # nearest, linear, mipmap, anisotropic
        edit(inst, "mipmap0", input_filter)
        expected = render(ofxh, inst, True, BOTH, language)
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
