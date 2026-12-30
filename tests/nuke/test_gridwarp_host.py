"""GridWarp on openfx's Python host (the ofxh module): what hostDemo and the reference can't check.

hostDemo has no transition context and no draft renders. Here, through the ofxh module
(openfx's HostSupport Python bindings, -DOFX_PYTHON_BINDINGS=ON, on PYTHONPATH), with a small project of square
pixels:
- the transition context: an instance is created (its mandated Transition param exists), and Transition 0.25 with
  equal grids gives 0.75 SourceFrom + 0.25 SourceTo;
- tiles: an input that gives only the region of interest that the plug-in asked for, as a host that renders its
  inputs in tiles would, gives each tile of a curved warp as the same region of the full render, in draft renders
  (Impulse, with the draft's own lattices) and not;
- a Mask connected without an image (none at that time, or none in the window) masks the warp out: the output is
  the Source, and the full warp with Invert;
- Output Destination is the Destination input itself, as isIdentity says, whatever the mask;
- Morph with Mix 0 samples the Destination not at all: an infinite pixel there gives no NaN;
- the grids that follow Divisions or a new Source are set without an edit block: a host may send these changes from
  its undo and redo, where a block would be a new undo step;
- after a host restored the defaults and reported every param as a user edit, changed or not (as Natron does), the
  grids still follow the Source and Divisions, until a point is really edited (Divisions then resamples them);
- a grid whose points are in other params (gridLayout) renders the same;
- a grid fitted by Resize to Image to a Destination of another format is not an edited grid: it follows Divisions.
No reference host is needed: the test is skipped without ofxh or without the plug-in.
"""

import os

import numpy as np
import pytest

PLUGIN = "net.sf.openfx.GridWarp"
W, H = 96, 72  # the project, in pixels (square pixels: canonical coordinates are pixels)
WINDOW = (0, 0, W, H)


@pytest.fixture(scope="module")
def ofxh(request):
    """ofxh, initialized with the plug-in's directory (skipped without ofxh or the plug-in)."""
    ofxh = pytest.importorskip("ofxh", reason="needs openfx's ofxh module on PYTHONPATH (-DOFX_PYTHON_BINDINGS=ON)")
    prefix = request.config.getoption("--ofx-prefix")
    if not prefix:
        pytest.skip("no --ofx-prefix")
    plugins = os.path.join(prefix, "OFX", "Plugins")

    class Host(ofxh.Host):
        def message(self, message_type, message_id, text):
            print("%s: %s" % (message_type, text))

    ofxh.init(Host(), [plugins], use_env_path=False)
    if ofxh.get_plugin(PLUGIN) is None:
        ofxh.shutdown()
        pytest.skip("%s is not in %s" % (PLUGIN, plugins))
    yield ofxh
    ofxh.shutdown()


def solid(r, g, b, a):
    img = np.empty((H, W, 4), np.float32)
    img[...] = (r, g, b, a)
    return img


def checker(n):
    y, x = np.mgrid[0:H, 0:W]
    v = (((x // n) + (y // n)) % 2).astype(np.float32)
    return np.stack([v, 1. - v, .25 + .5 * v, np.ones_like(v)], axis=-1)


# NO_IMAGE: an input that is connected but has no image
NO_IMAGE = object()


def instance(ofxh, context, inputs):
    """An instance whose inputs are images (H x W x 4 float32 arrays), or NO_IMAGE."""
    class Clip(ofxh.ClipInstance):
        """An input that gives only the part of its image that the plug-in asked for (roi, canonical)."""

        def __init__(self, image=None):
            super().__init__()
            self.image = image
            self.roi = None  # (x1, y1, x2, y2), or None: all of it
            if image is not None:
                self.unmapped_bit_depth = "float"
                self.unmapped_components = "rgba"

        @property
        def connected(self):
            return self.is_output or self.image is not None

        def region_of_definition(self, time, view):
            if self.is_output or self.image is None:
                return super().region_of_definition(time, view)
            return (0., 0., float(W), float(H))

        def get_image(self, time, view, bounds, plane="Colour"):
            if self.is_output or self.image is None:
                return super().get_image(time, view, bounds, plane)
            if self.image is NO_IMAGE:
                return None
            x1, y1, x2, y2 = WINDOW
            if self.roi is not None:
                x1 = max(x1, int(np.floor(self.roi[0])))
                y1 = max(y1, int(np.floor(self.roi[1])))
                x2 = min(x2, int(np.ceil(self.roi[2])))
                y2 = min(y2, int(np.ceil(self.roi[3])))
            return ofxh.ImageData(np.ascontiguousarray(self.image[y1:y2, x1:x2]), (x1, y1, x2, y2))

    class Instance(ofxh.ImageEffectInstance):
        def __init__(self):
            super().__init__()
            self.project_size = self.project_extent = (W, H)
            self.project_pixel_aspect_ratio = 1.
            self.edit_blocks = []  # the names of the plug-in's edit blocks (paramEditBegin)

        def edit_begin(self, name):
            self.edit_blocks.append(name)

        def new_clip_instance(self, desc, index):
            return Clip(inputs.get(desc.name))

    inst = ofxh.create_instance(ofxh.get_plugin(PLUGIN), context, Instance())
    assert inst is not None, "no %s instance" % context
    return inst


def ok(stat):
    """An action that succeeded (or that the plug-in left to the host)."""
    return stat in (type(stat).OK, type(stat).ReplyDefault)


def set_up_instance(inst, **params):
    """Create the instance, set its params and get its clip preferences (not named setup: pytest < 8 would call it
    as a module setup)."""
    assert ok(inst.create_instance_action())
    for name, value in params.items():
        assert ok(inst.set_param(name, value)), name
    assert ok(inst.get_clip_preferences_action())


def render(inst, window=WINDOW, draft=False, rois=None):
    """The output's pixels in window; rois: the inputs' regions of interest, as the plug-in gave them."""
    for clip in inst.clips.values():
        if not clip.is_output:
            clip.roi = None if rois is None else rois.get(clip.name)
    assert ok(inst.begin_sequence_render_action(0., 0., draft=draft))
    stat, outputs = inst.render_action(0., window, draft=draft)
    assert ok(stat)
    assert ok(inst.end_sequence_render_action(0., 0.))
    return outputs["Colour"].pixels


# the centre point (48, 36) of the default 5 x 5 destination grid moved, and its tangents lengthened
MOVED = {"destination_p12": (56., 42.), "destination_e12": (20., 0.), "destination_w12": (-20., 0.),
         "destination_n12": (0., 15.), "destination_s12": (0., -15.), "submeshResolution": 10}


def test_gridwarp_transition(ofxh):
    """The transition context: Transition 0.25 with equal grids is a dissolve, 0.75 SourceFrom + 0.25 SourceTo."""
    a, b = solid(.2, .4, .6, 1.), solid(1., 0., 0., 1.)
    with instance(ofxh, "transition", {"SourceFrom": a, "SourceTo": b}) as inst:
        set_up_instance(inst, Transition=.25)
        np.testing.assert_allclose(render(inst), .75 * a + .25 * b, rtol=0., atol=1e-6)


# both grids curved: the destination's centre point moved to (64, 48), its tangents 40 and 30 long, and the
# source's to (40, 30), its tangents turned back; with a draft render's lattices differing from the full render's,
# and a filter's reach, a region of interest computed from the full render's lattices misses source pixels that a
# draft tile reads (42 of the 48 pixels of the Cubic tile, 24 of the Lanczos6 one)
CURVED = {"destination_p12": (64., 48.), "destination_e12": (40., 0.), "destination_w12": (-40., 0.),
          "destination_n12": (0., 30.), "destination_s12": (0., -30.),
          "source_p12": (40., 30.), "source_e12": (-30., 0.), "source_w12": (30., 0.),
          "source_n12": (0., -25.), "source_s12": (0., 25.), "submeshResolution": 10}
# (draft, filter, grids, windows)
TILES = {
    "full": (False, "Lanczos6", MOVED, ((40, 30, 60, 46), (30, 24, 50, 40), (50, 36, 70, 52))),
    "draft, Cubic": (True, "Cubic", CURVED, ((32, 30, 40, 36),)),
    "draft, Lanczos6": (True, "Lanczos6", CURVED, ((48, 30, 56, 36),)),
}


@pytest.mark.parametrize("name", TILES)
def test_gridwarp_tiles(ofxh, name):
    """A tile, whose input is cropped to the region of interest that the plug-in asks for, is the same region of the
    full render, in a draft render too."""
    draft, filter_name, grid, windows = TILES[name]
    with instance(ofxh, "general", {"Source": checker(3)}) as inst:
        set_up_instance(inst, filter=filter_name, **grid)
        full = render(inst, draft=draft)
        for window in windows:
            stat, rois = inst.get_regions_of_interest_action(0., tuple(float(v) for v in window), (1., 1.), 0)
            assert ok(stat)
            x1, y1, x2, y2 = window
            np.testing.assert_array_equal(render(inst, window, draft, rois), full[y1:y2, x1:x2])


def test_gridwarp_mask_without_image(ofxh):
    """A Mask connected without an image is a mask of 0: the Source unwarped, and the full warp with Invert."""
    src = checker(3)
    with instance(ofxh, "general", {"Source": src}) as inst:
        set_up_instance(inst, **MOVED)
        warped = render(inst)
    assert np.abs(warped - src).max() > .5  # the warp moves the checks
    with instance(ofxh, "general", {"Source": src, "Mask": NO_IMAGE}) as inst:
        set_up_instance(inst, **MOVED)
        np.testing.assert_array_equal(render(inst), src)
        assert ok(inst.set_param("maskInvert", True))
        np.testing.assert_array_equal(render(inst), warped)


def test_gridwarp_output_destination(ofxh):
    """Output Destination is the Destination itself, as isIdentity says, with a mask of 0 too (no dissolve to the
    Source)."""
    src, dst = solid(.2, .4, .6, 1.), checker(4)
    with instance(ofxh, "general", {"Source": src, "Destination": dst, "Mask": solid(0., 0., 0., 0.)}) as inst:
        set_up_instance(inst, output="Destination", **MOVED)
        np.testing.assert_array_equal(render(inst), dst)


def test_gridwarp_morph_mix_0(ofxh):
    """Morph with Mix 0 is the Source warped alone: an infinite Destination pixel gives no NaN (0 * inf)."""
    src, dst = checker(3), solid(1., 0., 0., 1.)
    with instance(ofxh, "general", {"Source": src, "Destination": dst}) as inst:
        set_up_instance(inst, output="Morph", warp=.5, mix=0., **MOVED)
        want = render(inst)
    dst[30:40, 40:56] = np.inf
    with instance(ofxh, "general", {"Source": src, "Destination": dst}) as inst:
        set_up_instance(inst, output="Morph", warp=.5, mix=0., **MOVED)
        out = render(inst)
    assert np.isfinite(out).all()
    np.testing.assert_array_equal(out, want)


def user_changed(inst, *names):
    """The host's report of a user's change of the params."""
    inst.begin_instance_changed_action()
    for name in names:
        assert ok(inst.param_changed_action(name)), name
    inst.end_instance_changed_action()


def test_gridwarp_edit_blocks(ofxh):
    """The user's change of Divisions, then a new Source, rebuild both grids without an edit block; the button
    Resize to Image makes one."""
    with instance(ofxh, "general", {"Source": checker(3)}) as inst:
        set_up_instance(inst)
        inst.edit_blocks.clear()

        assert ok(inst.set_param("divisions", 3))
        user_changed(inst, "divisions")
        assert inst.get_param("gridColumns") == inst.get_param("gridRows") == 3
        assert inst.get_param("source_p4") == inst.get_param("destination_p4") == (W / 2., H / 2.)
        assert inst.edit_blocks == []

        inst.clips["Source"].format = (10, 20, 50, 60)
        inst.begin_instance_changed_action()
        assert ok(inst.clip_changed_action("Source"))
        inst.end_instance_changed_action()
        assert inst.get_param("source_p4") == inst.get_param("destination_p4") == (30., 40.)
        assert inst.edit_blocks == []

        assert ok(inst.press("sourceResizeToImage"))
        assert inst.edit_blocks == ["sourceResizeToImage"]


def test_gridwarp_resize_to_destination(ofxh):
    """Resize to Image fits the destination grid to the Destination's format, which is not the Source's: this is not an
    edit, and Divisions then rebuilds both grids over the Source's format."""
    with instance(ofxh, "general", {"Source": checker(3), "Destination": checker(4)}) as inst:
        set_up_instance(inst)
        inst.clips["Destination"].format = (10, 7, 77, 60)
        assert ok(inst.press("destinationResizeToImage"))
        assert inst.get_param("destination_p0") == (10., 7.) and inst.get_param("destination_p24") == (77., 60.)

        assert ok(inst.set_param("divisions", 7))
        user_changed(inst, "divisions")
        assert inst.get_param("gridColumns") == inst.get_param("gridRows") == 7
        for grid in ("source", "destination"):
            assert inst.get_param(grid + "_p0") == (0., 0.) and inst.get_param(grid + "_p48") == (W, H)


@pytest.mark.parametrize("edit", ["value", "tangent", "key"])
@pytest.mark.parametrize("source", [None, WINDOW, (10, 7, 77, 60)], ids=["no Source", "Source", "other format"])
def test_gridwarp_restore_defaults(ofxh, source, edit):
    """Restore Defaults after an edit: every param has its default, then each one is reported as a user edit, in the
    order of their definition. Both grids are fitted to the Source again (to the project, without a Source), and
    rebuilt by Divisions, until a point is edited: by its value, by a tangent, or by a key that keeps its value."""
    with instance(ofxh, "general", {} if source is None else {"Source": checker(3)}) as inst:
        set_up_instance(inst)
        if source is not None:
            inst.clips["Source"].format = source
        x1, y1, x2, y2 = source or WINDOW

        def is_fitted(n):
            last = n * n - 1
            for grid in ("source", "destination"):
                np.testing.assert_allclose(inst.get_param(grid + "_p0"), (x1, y1), atol=1e-6)
                np.testing.assert_allclose(inst.get_param("%s_p%d" % (grid, last)), (x2, y2), atol=1e-6)
                np.testing.assert_allclose(inst.get_param(grid + "_e0"), ((x2 - x1) / (n - 1.) / 3., 0.), atol=1e-6)
            return inst.get_param("gridColumns") == inst.get_param("gridRows") == n

        assert ok(inst.set_param("source_p12", (3., 4.)))
        user_changed(inst, "source_p12")

        names = list(inst.param_values())
        for name in names:
            assert ok(inst.set_param(name, inst.param_initial(name))), name
        user_changed(inst, *names)
        assert is_fitted(5)
        assert ok(inst.set_param("divisions", 7))
        user_changed(inst, "divisions")
        assert is_fitted(7)

        name = "destination_e24" if edit == "tangent" else "destination_p24"
        x, y = inst.get_param(name)
        value = (x, y) if edit == "key" else (x + .01, y)
        assert ok(inst.set_param(name, value, time=0. if edit == "key" else None))
        user_changed(inst, name)
        assert ok(inst.set_param("divisions", 4))
        user_changed(inst, "divisions")
        # the edited grids are resampled, not built again: the points that stay keep their params (gridLayout)
        assert inst.get_param("gridColumns") == inst.get_param("gridRows") == 4 and inst.get_param("gridLayout")
        assert ok(inst.set_param("divisions", 7))
        user_changed(inst, "divisions")
        assert inst.get_param("gridColumns") == 7 and not inst.get_param("gridLayout") and inst.get_param(name) == value


def test_gridwarp_layout(ofxh):
    """A grid whose points are in other params (gridLayout) renders as the same grid with its points in order, and a
    gridLayout for another number of points is ignored."""
    order = list(range(25))
    order[6], order[12], order[24] = 575, 30, 6
    with instance(ofxh, "general", {"Source": checker(3)}) as inst:
        set_up_instance(inst, **CURVED)
        curved = render(inst)
        layout = " ".join(str(k) for k in [5, 5] + order)
        for grid in ("source", "destination"):
            for suffix in "pnsew":
                values = [inst.get_param("%s_%s%d" % (grid, suffix, k)) for k in range(25)]
                for k in (6, 12, 24):
                    assert ok(inst.set_param("%s_%s%d" % (grid, suffix, k), (1., 2.)))
                for k in (6, 12, 24):
                    assert ok(inst.set_param("%s_%s%d" % (grid, suffix, order[k]), values[k]))
        assert np.abs(render(inst) - curved).max() > .5
        assert ok(inst.set_param("gridLayout", layout))
        np.testing.assert_array_equal(render(inst), curved)
    with instance(ofxh, "general", {"Source": checker(3)}) as inst:
        set_up_instance(inst, gridLayout="6 5" + layout[3:], **CURVED)
        np.testing.assert_array_equal(render(inst), curved)
