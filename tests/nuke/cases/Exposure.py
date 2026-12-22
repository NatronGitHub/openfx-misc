"""The compatibility cases of Exposure (net.sf.openfx.ExposurePlugin)."""

from cases.common import DOCUMENTED, MASKED, Script, case, ofx_id, twin

CASES = []

# Exposure: the menu's Exposure node is EXPTool. Red, Green and Blue are in
# the unit of Adjust In (mode), the same on both sides: 90 Cineon code
# values per stop, 12.5 per printer light, 500 per density. The outputs go
# well above 1 (x47 for one density): relative tolerance in RGB.
EXPOSURE = ofx_id("ExposurePlugin")

EXPOSURE_TOL = {"relative": "rgb"}


def _rgb_knobs(red, green=None, blue=None):
    """The reference's red, green and blue knobs (one value for all, or
    three), which are also our params."""
    return {"red": red, "green": red if green is None else green,
            "blue": red if blue is None else blue}


CASES += [
    case("Exposure defaults", ("EXPTool", {}), (EXPOSURE, {}), input="Aa",
         channels="rgba"),
    # Densities is the default Adjust In
    case("Exposure densities 0.5 (default Adjust In)",
         ("EXPTool", _rgb_knobs(.5)), (EXPOSURE, _rgb_knobs(.5)),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure densities -0.3",
         ("EXPTool", dict(_rgb_knobs(-.3), mode="Densities")),
         (EXPOSURE, dict(_rgb_knobs(-.3), mode="Densities")),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure stops 1", ("EXPTool", dict(mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure stops -1.5",
         ("EXPTool", dict(mode="Stops", **_rgb_knobs(-1.5))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(-1.5))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure lights 3", ("EXPTool", dict(mode="Lights", **_rgb_knobs(3.))),
         (EXPOSURE, dict(mode="Lights", **_rgb_knobs(3.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure Cineon code values 45",
         ("EXPTool", dict(mode="Cineon", **_rgb_knobs(45.))),
         (EXPOSURE, dict(mode="Cineon", **_rgb_knobs(45.))), input="ramp",
         **EXPOSURE_TOL),
    # The Cineon colorspace adds code values / 1023
    case("Exposure Cineon colorspace, stops 1",
         ("EXPTool", dict(colorspace="Cineon", mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, lights -4",
         ("EXPTool", dict(colorspace="Cineon", mode="Lights",
                          **_rgb_knobs(-4.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Lights",
                         **_rgb_knobs(-4.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, densities 0.2",
         ("EXPTool", dict(colorspace="Cineon", **_rgb_knobs(.2))),
         (EXPOSURE, dict(colorspace="Cineon", **_rgb_knobs(.2))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, Cineon code values 30",
         ("EXPTool", dict(colorspace="Cineon", mode="Cineon",
                          **_rgb_knobs(30.))),
         (EXPOSURE, dict(colorspace="Cineon", mode="Cineon",
                         **_rgb_knobs(30.))), input="ramp", **EXPOSURE_TOL),
    # Gang off: each channel its own change (off by default here, on in the
    # reference: set explicitly on both sides)
    case("Exposure gang off, stops 1, -0.5, 0.25",
         ("EXPTool", dict(gang=False, mode="Stops",
                          **_rgb_knobs(1., -.5, .25))),
         (EXPOSURE, dict(gang=0, mode="Stops", **_rgb_knobs(1., -.5, .25))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure gang off, Cineon colorspace, densities 0.1, -0.2, 0.3",
         ("EXPTool", dict(gang=False, colorspace="Cineon",
                          **_rgb_knobs(.1, -.2, .3))),
         (EXPOSURE, dict(gang=0, colorspace="Cineon",
                         **_rgb_knobs(.1, -.2, .3))),
         input="ramp", **EXPOSURE_TOL),
    # Black Point b: output = m * input + (m - 1) * b / (1 - b)
    case("Exposure black point 0.1, stops 1",
         ("EXPTool", dict(blackpoint=.1, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[.1] * 3, mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 0.1, 0.2, -0.1, stops -1",
         ("EXPTool", dict(blackpoint=[.1, .2, -.1], mode="Stops",
                          **_rgb_knobs(-1.))),
         (EXPOSURE, dict(blackPoint=[.1, .2, -.1], mode="Stops",
                         **_rgb_knobs(-1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 2, stops 2",
         ("EXPTool", dict(blackpoint=2., mode="Stops", **_rgb_knobs(2.))),
         (EXPOSURE, dict(blackPoint=[2.] * 3, mode="Stops",
                         **_rgb_knobs(2.))), input="ramp", **EXPOSURE_TOL),
    # b = 1: the zero of the light is at infinity, every output is
    # infinite (of the sign of the change)
    case("Exposure black point 1, stops 1 (infinite)",
         ("EXPTool", dict(blackpoint=1., mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[1.] * 3, mode="Stops",
                         **_rgb_knobs(1.))), input="ramp", **EXPOSURE_TOL),
    case("Exposure black point 1, no change",
         ("EXPTool", {"blackpoint": 1.}),
         (EXPOSURE, {"blackPoint": [1.] * 3}), input="ramp"),
    case("Exposure black point 0.1, Cineon colorspace (not used)",
         ("EXPTool", dict(blackpoint=.1, colorspace="Cineon", mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(blackPoint=[.1] * 3, colorspace="Cineon",
                         mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    # Alpha is never changed, even with alpha in the reference's channels
    case("Exposure stops 1, channels rgba (alpha unchanged)",
         ("EXPTool", dict(channels="rgba", mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))), input="Aa",
         channels="rgba", **EXPOSURE_TOL),
    case("Exposure stops 1, red only",
         ("EXPTool", dict(channels=Script("rgba.red"), mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(NatronOfxParamProcessG=0, NatronOfxParamProcessB=0,
                         mode="Stops", **_rgb_knobs(1.))), input="ramp",
         **EXPOSURE_TOL),
    case("Exposure stops 1 on a mask",
         ("EXPTool", dict(MASKED, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         **EXPOSURE_TOL),
    # the weight mask x Mix is clamped to [0, 1] (#557)
    case("Exposure stops 1, mask -0.5 to 1.5",
         ("EXPTool", dict(MASKED, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mode="Stops", **_rgb_knobs(1.))),
         nuke_inputs=["ramp", "mask_beyond"],
         clips={"Source": "ramp", "Mask": "mask_beyond"}, **EXPOSURE_TOL),
    case("Exposure stops 1, fringe on an inverted mask",
         ("EXPTool", dict(MASKED, invert_mask=True, fringe=True, mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(maskInvert=1, maskFringe=1, mode="Stops",
                         **_rgb_knobs(1.))),
         nuke_inputs=["ramp", "mask"], clips={"Source": "ramp",
                                              "Mask": "mask"},
         **EXPOSURE_TOL),
    case("Exposure stops 1, mix 0.5",
         ("EXPTool", dict(mix=.5, mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(mix=.5, mode="Stops", **_rgb_knobs(1.))),
         input="ramp", **EXPOSURE_TOL),
    case("Exposure stops 1 unpremult by alpha",
         ("EXPTool", dict(unpremult="rgba.alpha", mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, mode="Stops", **_rgb_knobs(1.))),
         input="premult", channels="rgba", **EXPOSURE_TOL),
    # alpha from -0.5 to 1.44 ("Aa"): black where it is 0 or less, the colour
    # processed as it is where it is 1 or more, the alpha kept
    # (https://github.com/NatronGitHub/openfx-supportext/issues/414)
    case("Exposure stops 1 unpremult by alpha, alpha outside [0, 1]",
         ("EXPTool", dict(unpremult="rgba.alpha", mode="Stops",
                          **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, mode="Stops", **_rgb_knobs(1.))),
         input="Aa", channels="rgba", **EXPOSURE_TOL),
    case("Exposure Cineon colorspace, stops 1 unpremult by alpha",
         ("EXPTool", dict(unpremult="rgba.alpha", colorspace="Cineon",
                          mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, colorspace="Cineon", mode="Stops",
                         **_rgb_knobs(1.))),
         input="premult", **EXPOSURE_TOL),
    case("Exposure stops 1 invert (un)premult (1 - alpha)",
         ("EXPTool", dict(unpremult="rgba.alpha", invert_unpremult=True,
                          mode="Stops", **_rgb_knobs(1.))),
         (EXPOSURE, dict(premult=1, premultInvert=1, mode="Stops",
                         **_rgb_knobs(1.))),
         input="Aa", channels="rgba", **EXPOSURE_TOL),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # Exposure with Black Point 1 and no exposure change (red, green and
        # blue 0): the reference outputs NaN in every processed channel (on
        # the ramp, from -1 to 3), where ours leaves the image unchanged. No
        # change must be no change; with a change, both sides give the same
        # infinite values ("Exposure black point 1, stops 1 (infinite)"), as
        # (m - 1) * b / (1 - b) is infinite at b = 1. All 1024 compared
        # pixels differ, by a NaN, so no twin.
        ("Exposure black point 1, no change", None),
        # Fringe with Invert Mask: inside the mask, the reference leaves the
        # effect out, with a hard edge where the soft edge reaches 1; ours
        # applies it fully there. The note, with this case's values, is in
        # cases/Grade.py.
        ("Exposure stops 1, fringe on an inverted mask", twin(259, 1.1))],
}
