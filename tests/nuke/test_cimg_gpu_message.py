"""The persistent message of a CImg filter on openfx's Python host (the ofxh module): a good render clears it.

A render that fails (e.g. on images that aren't float) leaves a message on the node, which a host shows until the
plug-in clears it. The CPU render clears it once its images are good, and a GPU render must too: else the error stays
on the node after the user fixed its input. hostDemo can't check this: it makes an instance for each run. Here the
host gives Blur a message, as if an earlier render had left it, and renders on the CPU, and with each GPU API that
ofxh was built with (-DOFX_HOSTSUPPORT_METAL=ON, _OPENCL or _CUDA).
No reference host is needed: the test is skipped without ofxh, without the plug-in, or without a GPU that renders it.
"""

import os

import numpy as np
import pytest

PLUGIN = "net.sf.cimg.CImgBlur"
W, H = 64, 48
WINDOW = (0, 0, W, H)
try:
    import ofxh
except ImportError:
    ofxh = None
# the GPU APIs that ofxh was built with, and the argument of a render action with each
APIS = {api: mode for api, mode in (("metal", "buffers"), ("opencl", "buffers"), ("cuda", True))
        if ofxh and ofxh.build_config.get("OFX_HOSTSUPPORT_" + api.upper())}


@pytest.fixture(params=["cpu", *APIS])
def blur(request):
    """(a Blur instance with a message, the GPU argument of its render action)"""
    if ofxh is None:
        pytest.skip("needs openfx's ofxh module on PYTHONPATH (-DOFX_PYTHON_BINDINGS=ON)")
    prefix = request.config.getoption("--ofx-prefix")
    if not prefix:
        pytest.skip("no --ofx-prefix")
    api = request.param

    class Host(ofxh.Host):
        def message(self, message_type, message_id, text):
            print("%s: %s" % (message_type, text))

    class Source(ofxh.ClipInstance):
        unmapped_bit_depth, unmapped_components = "float", "rgba"
        connected = True

        def region_of_definition(self, time, view):
            return (0., 0., float(W), float(H))

        def get_image(self, time, view, bounds, plane="Colour"):
            return ofxh.ImageData(np.full((H, W, 4), .5, np.float32), WINDOW)

    class Instance(ofxh.ImageEffectInstance):
        def __init__(self):
            super().__init__()
            self.project_size = self.project_extent = (W, H)
            self.project_pixel_aspect_ratio = 1.
            self.shown = None

        def new_clip_instance(self, desc, index):
            return Source() if desc.name == "Source" else ofxh.ClipInstance()

        def persistent_message(self, message_type, message_id, text):
            self.shown = text
            return ofxh.Stat.OK

        def clear_persistent_message(self):
            self.shown = None
            return ofxh.Stat.OK

    ofxh.init(Host(), [os.path.join(prefix, "OFX", "Plugins")], use_env_path=False,
              **({api: True} if api in APIS else {}))
    try:
        plugin = ofxh.get_plugin(PLUGIN)
        if plugin is None:
            pytest.skip("%s is not in %s" % (PLUGIN, prefix))
        with ofxh.create_instance(plugin, "general", Instance()) as inst:
            inst.create_instance_action()
            inst.get_clip_preferences_action()
            if api in APIS and inst.render_mode(**{api: True}) == "cpu":
                pytest.skip("no %s render here" % api)
            yield inst, {api: APIS[api]} if api in APIS else {}
    finally:
        ofxh.shutdown()


def test_good_render_clears_the_message(blur):
    inst, gpu = blur
    inst.shown = "the error of an earlier render"
    inst.begin_sequence_render_action(0., 0., **gpu)
    stat, _ = inst.render_action(0., WINDOW, **gpu)
    inst.end_sequence_render_action(0., 0., **gpu)
    assert stat == type(stat).OK
    for api in gpu:
        assert getattr(inst, api + "_result") == "ok"  # not a CPU retry
    assert inst.shown is None
