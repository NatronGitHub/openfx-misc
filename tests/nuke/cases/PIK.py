"""The compatibility cases of PIK (net.sf.openfx.PIK)."""

from cases.common import case, ofx_id

CASES = []

# The IBKGizmoV3 gizmo, with its inputs fg and c; PIK's Fg is Source.
PIK_INPUTS = {"nuke_inputs": ["hues01", "screen"],
              "clips": {"Source": "hues01", "C": "screen"},
              "channels": "rgba", "tolerance": 1e-3}

PIK_GREEN_INPUTS = {**PIK_INPUTS, "nuke_inputs": ["hues01", "screen_green"],
                    "clips": {"Source": "hues01", "C": "screen_green"}}

PIK_BLUE = {"screenType": "C-Blue", "show": "Premultiplied"}

PIK_GREEN = {"screenType": "C-Green", "show": "Premultiplied"}

CASES += [
    case("PIK C-blue on IBK (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **PIK_INPUTS),
    # RGBA Legal is on in the gizmo's IBK node, without a knob of its own.
    case("PIK C-blue, RGBA legal off (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_BLUE, "rgbal": 0}),
         nuke_post="n.node('IBK1')['rgbal'].setValue(False)", **PIK_INPUTS),
    case("PIK C-green (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green"}), (ofx_id("PIK"), PIK_GREEN),
         **PIK_GREEN_INPUTS),
    case("PIK C-blue, no screen subtraction (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_BLUE, "ss": 0}), **PIK_INPUTS),
    case("PIK C-blue, luminance match (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1}), **PIK_INPUTS),
    case("PIK C-blue, luminance match, screen range 0.5 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": .5}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": .5}),
         **PIK_INPUTS),
    case("PIK C-blue, luminance level 0.5 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "luma": .5,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "luma": .5,
                          "llEnable": 1}), **PIK_INPUTS),
    # The gizmo's default luminance level, 0, with its Enable.
    case("PIK C-blue, luminance level 0 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "luma": 0.,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "luma": 0.,
                          "llEnable": 1}), **PIK_INPUTS),
    case("PIK C-green, luminance level 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "lm_enable": True, "luma": .3,
                         "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "lmEnable": 1, "luma": .3,
                          "llEnable": 1}), **PIK_GREEN_INPUTS),
    # Screen range 2: the screen excess of the screen colour times the
    # screen range is above 1, where it is clamped.
    case("PIK C-blue, luminance level 1, screen range 2 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": 2.,
                         "luma": 1., "ll_enable": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": 2.,
                          "luma": 1., "llEnable": 1}), **PIK_INPUTS),
    # Negative screen colour components count as 0 in the key, not in the
    # screen subtraction (RGB above 1, alpha raised to 1 by RGBA Legal).
    case("PIK C-blue, negative screen colour, bright Fg (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **{**PIK_INPUTS, "nuke_inputs": ["fg_bright", "screen_negative"],
            "clips": {"Source": "fg_bright", "C": "screen_negative"}}),
    case("PIK C-blue, negative screen colour, dark Fg (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         **{**PIK_INPUTS, "nuke_inputs": ["fg_dark", "screen_negative"],
            "clips": {"Source": "fg_dark", "C": "screen_negative"}}),
    # A screen range of 0: opaque, without screen subtraction.
    case("PIK C-blue, luminance match, screen range 0 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": 0.}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": 0.}),
         **PIK_INPUTS),
    case("PIK C-blue, autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1}), **PIK_INPUTS),
    case("PIK C-blue, autolevels, cyan and magenta (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True, "cyan": True,
                         "magenta": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1, "cyan": 1,
                          "magenta": 1}), **PIK_INPUTS),
    case("PIK C-green, autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1}),
         **PIK_GREEN_INPUTS),
    case("PIK C-green, autolevels, yellow and cyan (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True,
                         "yellow": True, "cyan": True}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1, "yellow": 1,
                          "cyan": 1}), **PIK_GREEN_INPUTS),
    # Weights below 0.5: the two other channels are limited to the screen
    # channel where it is not the largest.
    case("PIK C-blue, autolevels, weights 0.2 and 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "autolevels": True,
                         "red_weight": .2, "blue_green_weight": .3}),
         (ofx_id("PIK"), {**PIK_BLUE, "autolevels": 1, "redWeight": .2,
                          "blueGreenWeight": .3}), **PIK_INPUTS),
    case("PIK C-green, autolevels, yellow, weights 0.2 and 0.3 (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-green", "autolevels": True, "yellow": True,
                         "red_weight": .2, "blue_green_weight": .3}),
         (ofx_id("PIK"), {**PIK_GREEN, "autolevels": 1, "yellow": 1,
                          "redWeight": .2, "blueGreenWeight": .3}),
         **PIK_GREEN_INPUTS),
    case("PIK C-blue, luminance match and autolevels (IBKGizmoV3)",
         ("IBKGizmoV3", {"st": "C-blue", "lm_enable": True, "level": .7,
                         "autolevels": True}),
         (ofx_id("PIK"), {**PIK_BLUE, "lmEnable": 1, "level": .7,
                          "autolevels": 1}), **PIK_INPUTS),
]


# Screen Subtraction off, with Clip Black/White and an outside mask. The
# reference's IBK keyer has a Screen Subtraction switch but no clip, masks
# or replace colours; its other keyer (Keylight) has those but always
# subtracts the screen. Measured on Keylight (Final Result, screen colour
# (0.2, 0.3, 0.9), Source (0.35, 0.3, 0.4, 0.7): matte a = 0.884615,
# colour P = (0.326923, 0.265385, 0.296154)):
# - Clip Black 0.5, Hard Colour: a' = 0.769231, colour (0.284281, 0.230769,
#   0.257525) = P a'/a (the premultiplied colour is scaled by a'/a).
# - Clip White 0.6, Hard Colour red: a' = 1, red 0.442308 = 0.326923 +
#   0.115385 (P plus (a' - a) times the replace colour).
# - Outside mask 0.4 (None or Hard Colour): a' = 0.530769 = 0.6 a, colour
#   (0.196154, 0.159231, 0.177692) = 0.6 P = P a'/a.
# - Inside mask 0.4, Hard Colour green: a' = 0.930769, green 0.311538 =
#   0.265385 + 0.046154 (P plus (a' - a) times the replace colour).
# So the colour follows the same two rules for the clip and both masks.
# How the masks set the matte differs: Keylight multiplies it by 1 - mask
# (outside) or takes a + mask - a mask (inside), where PIK takes
# min(a, 1 - mask) and max(a, mask); PIK.md lists this as a known
# difference. The reference here is therefore the IBK gizmo without screen
# subtraction (its colour is Fg times the matte), followed by an
# Expression that applies the clip, then PIK's outside-mask matte
# min(a, 1 - mask), with the two colour rules. PIK must give the same: Fg
# times the new matte, plus the replace colour times the raise.
def _pik_refine(clip_min, clip_max, replace, mask):
    """nuke_post: the clip, Hard Colour replace and outside mask after n."""
    a1 = ("a <= %g ? 0 : (a >= %g ? 1 : (a - %g) / %g)"
          % (clip_min, clip_max, clip_min, clip_max - clip_min))
    m = "min(max((x - 8) / 16, 0), 1)" if mask else "0"
    knobs = {"temp_name0": "a1", "temp_expr0": a1,
             "temp_name1": "m", "temp_expr1": m,
             "temp_name2": "a2", "temp_expr2": "a1 > 1 - m ? 1 - m : a1",
             "temp_name3": "k", "temp_expr3": "a1 > 0 ? a2 / a1 : 1",
             "expr3": "a2"}
    for i, ch in enumerate("rgb"):
        knobs["expr%d" % i] = ("(a1 >= a ? %s + (a1 - a) * %g : %s * a1 / a)"
                               " * k" % (ch, replace[i], ch))
    return "\n".join(["e = nuke.nodes.Expression(inputs=[n])"]
                     + ["e[%r].setValue(%r)" % kv for kv in knobs.items()]
                     + ["n = e"])


PIK_REPLACE = [.2, .6, .4]

PIK_NO_SS = {**PIK_BLUE, "ss": 0, "screenReplace": "Hard Color",
             "screenReplaceColor": PIK_REPLACE}

PIK_MASK_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                           "OutM": "mask"}}

CASES += [
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE, False), **PIK_INPUTS),
    case("PIK C-blue, no screen subtraction, outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), PIK_NO_SS),
         nuke_post=_pik_refine(0., 1., PIK_REPLACE, True), **PIK_MASK_INPUTS),
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8 and outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE, True), **PIK_MASK_INPUTS),
]

# The clean plate without a C input is transparent black (#328). (After the
# IBKGizmoV3 cases: the first case of a plug-in gives the node whose knob
# order test_param_order.py compares.)
CASES.append(case(
    "PIK Clean Plate, C disconnected (IBKColourV3, no input)",
    ("IBKColourV3", {"screen_type": "blue"}),
    (ofx_id("PIK"), {"screenType": "C-Blue", "show": "Clean Plate"}),
    nuke_inputs=[None], clips={"Source": "hues01"}, channels="rgba"))

# Parameter order (test_param_order.py).
PARAM_NAMES = {
    "screenType": "st", "color": "colour", "ubl": "ublu",
    "ubc": "ubcr"}
