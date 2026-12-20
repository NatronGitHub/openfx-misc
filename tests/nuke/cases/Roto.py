"""The compatibility cases of Roto (net.sf.openfx.RotoPlugin)."""

from cases.common import DOCUMENTED, PARAM_OUTPUT, case, ofx_id, twin

CASES = []


# A Roto shape on [8, 24) x [8, 24) (exact pixel coverage); the OFX Roto
# input is the "rect" image. Nuke's knob default output is alpha
# (knobdefaults.py; the built-in default is rgba): the harness applies it
# too, and it is pinned so that the cases state it. Nuke's Clip To default
# is format; Roto's is No Clip (Natron's RotoPaint uses it internally):
# Format is set explicitly.
def _roto_shape(x2, y2):
    return "\n".join([
        "import nuke.rotopaint as rp",
        "shape = rp.Shape(n['curves'])",
        "for px, py in ((8, 8), (%d, 8), (%d, %d), (8, %d)):" % (x2, x2, y2,
                                                                  y2),
        "    shape.append([px, py])",
        "n['curves'].rootLayer.append(shape)"])


ROTO = {"nuke_inputs": ["Aa01"], "clips": {"Source": "Aa01", "Roto": "rect"},
        "nuke_post": _roto_shape(24, 24), "channels": "rgba"}

ROTO_BOX = {**ROTO, "nuke_inputs": ["Aa01_box"],
            "clips": {"Source": "Aa01_box", "Roto": "rect"}}

# A shape beyond the 32x32 format, up to (40, 40), compared up to 48.
ROTO_BEYOND = {**ROTO, "clips": {"Source": "Aa01", "Roto": "rect_beyond"},
               "nuke_post": _roto_shape(40, 40), "region": (0, 0, 48, 48)}

ROTO_FORMAT = {"clipType": "Format"}

CASES += [
    case("Roto defaults, clip to format", ("Roto", {"output": "alpha"}),
         (ofx_id("RotoPlugin"), ROTO_FORMAT), **ROTO),
    case("Roto output rgba", ("Roto", {"output": "rgba"}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "NatronOfxParamProcessR": 1,
                                 "NatronOfxParamProcessG": 1,
                                 "NatronOfxParamProcessB": 1}), **ROTO),
    case("Roto premultiply rgb",
         ("Roto", {"output": "alpha", "premultiply": "rgb"}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "premultiply": 1}), **ROTO),
    case("Roto replace", ("Roto", {"output": "alpha", "replace": True}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "replace": 1}), **ROTO),
    case("Roto premultiply rgb and replace",
         ("Roto", {"output": "alpha", "premultiply": "rgb",
                   "replace": True}),
         (ofx_id("RotoPlugin"), {**ROTO_FORMAT, "premultiply": 1,
                                 "replace": 1}), **ROTO),
    # Format and No Clip differ beyond the format.
    case("Roto clip to format, shape beyond the format",
         ("Roto", {"output": "alpha"}),
         (ofx_id("RotoPlugin"), ROTO_FORMAT), **ROTO_BEYOND),
    case("Roto clip to bbox, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "bbox"}),
         (ofx_id("RotoPlugin"), {"clipType": "BBox"}), **ROTO_BOX),
    case("Roto clip to intersect bbox+format, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "intersect bbox+format"}),
         (ofx_id("RotoPlugin"), {"clipType": "Intersect BBox+Format"}),
         **ROTO_BOX),
    case("Roto no clip, Source in a box",
         ("Roto", {"output": "alpha", "cliptype": "none"}),
         (ofx_id("RotoPlugin"), {"clipType": "No Clip"}), **ROTO_BOX),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Edges: the reference host repeats the edge pixels of the input
        # outside its bounding box, ours is black there (#318):
        # the note is in cases/Transform.py
        ("Roto no clip, Source in a box", twin(478, 2.0))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_OUTPUT
