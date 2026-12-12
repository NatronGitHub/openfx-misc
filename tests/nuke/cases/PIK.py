"""The compatibility cases of PIK (net.sf.openfx.PIK)."""

from cases.common import IMAGES, case, ofx_id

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


# The clip, the masks and the replace colours. The reference's IBK keyer has
# a Screen Subtraction switch but no clip, masks or replace colours; its
# other keyer (Keylight) has those but always subtracts the screen. Measured
# on Keylight (Final Result, screen colour (0.2, 0.3, 0.9), Source (0.35,
# 0.3, 0.4, 0.7): matte a = 0.884615, colour P = (0.326923, 0.265385,
# 0.296154)):
# - Clip Black 0.5, Hard Colour: a' = 0.769231, colour (0.284281, 0.230769,
#   0.257525) = P a'/a (the premultiplied colour is scaled by a'/a).
# - Clip White 0.6, Hard Colour red: a' = 1, red 0.442308 = 0.326923 +
#   0.115385 (P plus (a' - a) times the replace colour).
# - Outside mask 0.4 (None or Hard Colour): a' = 0.530769 = 0.6 a, colour
#   (0.196154, 0.159231, 0.177692) = 0.6 P.
# - Inside mask 0.4, Hard Colour green: a' = 0.930769 = a + 0.4 (1 - a),
#   green 0.311538 = 0.265385 + 0.046154 (P plus (a' - a) times the
#   replace colour).
# On 64 by 64 random sources (screen colour (0.2, 0.3, 0.9), random masks,
# all within 7e-7 of these rules; X the source, D the despilled colour, a
# the legalised matte, a0 the matte of the despill alone, before the
# legalisation):
# - Clip White 0.6, Source: D + (a' - a) / (1 - a) (X - D), with the
#   legalised a (2384 raised pixels, 892 of them legalised above a0); not
#   D + (a' - a) times the screen colour, nor (X - D) / (1 - a0).
# - Inside mask m: alpha a + m (1 - a); colour (1 - m) C + m O, where C is
#   the colour after the clip and O the pixel made opaque from a0 with the
#   Inside Replace method: X for Source, D + (1 - a0) R for Hard Colour,
#   also where Clip Black 0.4 lowered the matte first.
# - Outside mask m, after the inside mask: alpha and colour times 1 - m.
# PIK version 2 has these rules for the masks and Source (version 1 lowered
# the matte to min(a, 1 - m), raised it to max(a, m), and Source added
# (a' - a) X). With RGBA Legal off, the legalised matte is the matte of the
# despill. The reference here is therefore the IBK gizmo, followed by a Copy
# of the source to the layer pikfg (for Source) and an Expression that
# applies the clip, the inside mask and the outside mask with these rules.
# Without screen subtraction, the colour of the IBK gizmo is Fg times the
# matte, and the same rules apply (Source then gives Fg times the new
# matte). The masks are the ramp of the "mask" image, or a constant.
# Measured on Keylight as well (random source alpha and masks, within 2e-7,
# or 1.5e-5 where its 16-bit masks round):
# - Add To Inside Mask: the mask is m + a_s - m a_s (a_s the source alpha;
#   a_s alone with InM disconnected), then the inside mask rule above; not
#   max(m, a_s).
# - Clip White 0.6 with Hard Colour R1, then the inside mask with Hard
#   Colour R2: the blend starts from the clipped colour D + (a' - a) R1 and
#   goes to the same opaque pixel D + (1 - a0) R2.
# - With the alpha legalised above a0 (956 pixels), the opaque pixel is
#   built from a0.
_PIK_MASK = "min(max((x - 8) / 16, 0), 1)"

# a0, the matte of the despill alone (before RGBA Legal), of the source
# copied to pikfg, on the "screen" image (0.1, 0.2, 0.8) with the default
# weights (0.5): its key is 0.8 - 0.05 - 0.1 = 0.65.
_PIK_A0 = ("(pikfg.blue - 0.5 * pikfg.red - 0.5 * pikfg.green) <= 0 ? 1 : "
           "min(max(1 - (pikfg.blue - 0.5 * pikfg.red - 0.5 * pikfg.green)"
           " / 0.65, 0), 1)")


def _pik_refine(clip_min=0., clip_max=1., replace=None, inside=None,
                inside_color=None, inside_mask=_PIK_MASK, outside=False):
    """nuke_post: the clip, the masks and the replace colours after n.

    Args:
        clip_min: Clip Black.
        clip_max: Clip White.
        replace: the Screen Replace colour (Hard Color), or "source".
        inside: None (no inside mask), "source" or "hard" (the Inside
            Replace method; the opaque pixel of Hard Color is built from
            a0, on the "screen" image).
        inside_color: the Inside Replace colour of "hard".
        inside_mask: the Expression of the inside mask (the ramp by
            default).
        outside: whether the outside mask is the ramp.
    """
    lines = []
    if "source" in (replace, inside) or inside == "hard":
        lines += ["nuke.Layer('pikfg', ['pikfg.red', 'pikfg.green', "
                  "'pikfg.blue'])",
                  "c = nuke.nodes.Copy(inputs=[n, n.input(0)])"]
        lines += ["c['from%d'].setValue('rgba.%s')\n"
                  "c['to%d'].setValue('pikfg.%s')" % (i, ch, i, ch)
                  for i, ch in enumerate(("red", "green", "blue"))]
        lines.append("n = c")
    a1 = ("a <= %g ? 0 : (a >= %g ? 1 : (a - %g) / %g)"
          % (clip_min, clip_max, clip_min, clip_max - clip_min))
    mi = inside_mask if inside else "0"
    mo = _PIK_MASK if outside else "0"
    knobs = {"temp_name0": "a1", "temp_expr0": a1,
             "temp_name1": "mi", "temp_expr1": mi,
             "temp_name2": "mo", "temp_expr2": mo,
             "temp_name3": "a0", "temp_expr3": _PIK_A0 if inside else "a",
             "expr3": "(a1 + mi * (1 - a1)) * (1 - mo)"}
    for i, ch in enumerate(("r", "g", "b")):
        fg = "pikfg." + ("red", "green", "blue")[i]
        if replace == "source":
            raise_ = "(a1 - a) / max(1 - a, 1e-6) * (%s - %s)" % (fg, ch)
        else:
            raise_ = "(a1 - a) * %g" % (replace or (0., 0., 0.))[i]
        c = "(a1 >= a ? %s + %s : %s * a1 / a)" % (ch, raise_, ch)
        if inside == "source":
            opaque = fg
        else:
            opaque = "%s + (1 - a0) * %g" % (ch, (inside_color or
                                                  (0., 0., 0.))[i])
        knobs["expr%d" % i] = ("(%s + mi * (%s - %s)) * (1 - mo)"
                               % (c, opaque, c))
    return "\n".join(lines + ["e = nuke.nodes.Expression(inputs=[n])"]
                     + ["e[%r].setValue(%r)" % kv for kv in knobs.items()]
                     + ["n = e"])


PIK_REPLACE = [.2, .6, .4]

PIK_NO_SS = {**PIK_BLUE, "ss": 0, "screenReplace": "Hard Color",
             "screenReplaceColor": PIK_REPLACE}

PIK_MASK_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                           "OutM": "mask"}}

PIK_INSIDE_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                             "InM": "mask"}}

PIK_BOTH_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                           "InM": "half_mask",
                                           "OutM": "mask"}}

# hues01 with an alpha of 0.5, for Add to Inside Mask (PIK's Source only:
# the IBK gizmo keys hues01, of the same colours).
IMAGES["hues01_a05"] = {
    "nuke": IMAGES["hues01"]["nuke"][:3] + ("0.5",),
    "py": lambda x, y: IMAGES["hues01"]["py"](x, y)[:3] + (.5,)}

PIK_ADDED_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                            "Source": "hues01_a05",
                                            "InM": "mask"}}

PIK_ADDED_ONLY_INPUTS = {**PIK_INPUTS, "clips": {**PIK_INPUTS["clips"],
                                                 "Source": "hues01_a05"}}

PIK_INSIDE_HARD = {**PIK_BLUE, "rgbal": 0, "insideReplace": "Hard Color",
                   "insideReplaceColor": PIK_REPLACE}

_RGBAL_OFF = "n.node('IBK1')['rgbal'].setValue(False)\n"

CASES += [
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE), **PIK_INPUTS),
    case("PIK C-blue, no screen subtraction, outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), PIK_NO_SS),
         nuke_post=_pik_refine(replace=PIK_REPLACE, outside=True),
         **PIK_MASK_INPUTS),
    case("PIK C-blue, no screen subtraction, clip 0.2-0.8 and outside mask"
         " (IBKGizmoV3 + clip rules)",
         ("IBKGizmoV3", {"st": "C-blue", "ss": False}),
         (ofx_id("PIK"), {**PIK_NO_SS, "screenClipMin": .2,
                          "screenClipMax": .8}),
         nuke_post=_pik_refine(.2, .8, PIK_REPLACE, outside=True),
         **PIK_MASK_INPUTS),
    # With screen subtraction (the masks and Source of version 2).
    case("PIK C-blue, outside mask (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_BLUE),
         nuke_post=_pik_refine(outside=True), **PIK_MASK_INPUTS),
    case("PIK C-blue, inside mask, Hard Color, RGBA legal off"
         " (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_INSIDE_HARD),
         nuke_post=_RGBAL_OFF + _pik_refine(inside="hard",
                                            inside_color=PIK_REPLACE),
         **PIK_INSIDE_INPUTS),
    case("PIK C-blue, inside mask, Source (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_BLUE, "insideReplace": "Source"}),
         nuke_post=_pik_refine(inside="source"), **PIK_INSIDE_INPUTS),
    # Clip Black lowers the matte (Hard Color, which only adds where the
    # clip raises it), then the inside mask blends towards the opaque pixel.
    case("PIK C-blue, clip black 0.3, inside mask, Hard Color, RGBA legal"
         " off (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_INSIDE_HARD, "screenClipMin": .3,
                          "screenReplace": "Hard Color",
                          "screenReplaceColor": PIK_REPLACE}),
         nuke_post=_RGBAL_OFF + _pik_refine(.3, 1., PIK_REPLACE, "hard",
                                            PIK_REPLACE),
         **PIK_INSIDE_INPUTS),
    # The outside mask wins where both masks are 1.
    case("PIK C-blue, inside and outside masks, Hard Color, RGBA legal off"
         " (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}), (ofx_id("PIK"), PIK_INSIDE_HARD),
         nuke_post=_RGBAL_OFF + _pik_refine(inside="hard",
                                            inside_color=PIK_REPLACE,
                                            inside_mask="0.5",
                                            outside=True),
         **PIK_BOTH_INPUTS),
    # RGBA Legal on: the opaque pixel is built from the matte of the despill.
    case("PIK C-blue, inside mask, Hard Color (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_INSIDE_HARD, "rgbal": 1}),
         nuke_post=_pik_refine(inside="hard", inside_color=PIK_REPLACE),
         **PIK_INSIDE_INPUTS),
    # Clip White raises the matte with Hard Color, then the inside mask
    # blends from that colour.
    case("PIK C-blue, clip white 0.6, Hard Color, inside mask, Hard Color"
         " (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_INSIDE_HARD, "rgbal": 1, "screenClipMax": .6,
                          "screenReplace": "Hard Color",
                          "screenReplaceColor": [.9, .2, .4]}),
         nuke_post=_pik_refine(0., .6, [.9, .2, .4], "hard", PIK_REPLACE),
         **PIK_INSIDE_INPUTS),
    # Add to Inside Mask, Fg alpha 0.5: the union with the inside mask, and
    # the Fg alpha alone without one.
    case("PIK C-blue, add to inside mask, Hard Color (IBKGizmoV3 + mask"
         " rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_INSIDE_HARD, "rgbal": 1,
                          "sourceAlphaHandling": "Add to Inside Mask"}),
         nuke_post=_pik_refine(inside="hard", inside_color=PIK_REPLACE,
                               inside_mask="%s + 0.5 - 0.5 * (%s)"
                               % (_PIK_MASK, _PIK_MASK)),
         **PIK_ADDED_INPUTS),
    case("PIK C-blue, add to inside mask without InM, Source"
         " (IBKGizmoV3 + mask rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_BLUE, "insideReplace": "Source",
                          "sourceAlphaHandling": "Add to Inside Mask"}),
         nuke_post=_pik_refine(inside="source", inside_mask="0.5"),
         **PIK_ADDED_ONLY_INPUTS),
    case("PIK C-blue, clip white 0.6, Replace Source"
         " (IBKGizmoV3 + replace rules)",
         ("IBKGizmoV3", {"st": "C-blue"}),
         (ofx_id("PIK"), {**PIK_BLUE, "screenClipMax": .6,
                          "screenReplace": "Source"}),
         nuke_post=_pik_refine(0., .6, "source"), **PIK_INPUTS),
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
