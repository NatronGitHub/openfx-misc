"""The compatibility cases of DirBlur (net.sf.openfx.DirBlur)."""

from cases.common import (DB_C, DB_DEFPOS, DB_LIN, DB_RAD, DOCUMENTED,
    PARAM_DIRBLUR_NAMES, db, db_rod, quality_twin, twin, value_twin)

CASES = []

# A Source larger than the format: the reference's input grown by AdjBBox 6
# and 3 (5 and 3 pixels at the PAR), ours a Source on that box.
_DB_BIG = {"input": None, "nuke_inputs": ["hash"],
           "clips": {"Source": "hash_big"},
           "nuke_post": "a = nuke.nodes.AdjBBox(inputs=[n.input(0)])\n"
                        "a['numpixels'].setValue([6, 3])\nn.setInput(0, a)"}

CASES += [
    # --- Zoom (the default Type)
    # The defaults: Zoom, Length 5, centre (320, 240), R, G and B blurred,
    # alpha kept.
    db("defaults", {}, input="hash_holdout", **DB_DEFPOS),
    db("zoom, length 6", dict(DB_C, BlurLength=6)),
    db("zoom, length 4, samples 3",
        {"BlurLength": 4, "Samples": 3, "BlurCenter": [16, 16]},
        input="ramp"),
    # Samples 3 and 5: one sample less than length * samples, but not at
    # the length exactly from the centre
    db("zoom, length 4, samples 5",
        dict(DB_C, BlurLength=4, Samples=5)),
    db("zoom, length 3.5", {"BlurLength": 3.5, "BlurCenter": [16.5, 16.5]}),
    db("zoom, length 0", dict(DB_C, BlurLength=0)),
    db("zoom, length 100", dict(DB_C, BlurLength=100)),
    # (centre (-6.3, -9.6), outside of the image, not (10, 20): from a centre
    # on a whole pixel, some samples fall exactly half-way between two
    # pixels, whose rounding is not compared, the maintainer's decision of
    # 2026-12-10; and a centre in the image between pixels shows the row of
    # the centre, documented below)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match: 1 of the 256 samples of a pixel falls on the other
    # side of a pixel edge)
    db("zoom, samples 64",
        {"BlurLength": 4, "Samples": 64, "BlurCenter": [-6.3, -9.6]},
        tolerance=2.5e-3),
    # A centre outside of the image: Zoom reads black below and left of it
    # too
    db("zoom, centre bottom left",
        {"BlurLength": 6, "BlurCenter": [-200, -100]}),
    db("zoom, centre right", {"BlurLength": 10, "BlurCenter": [40, 8]}),
    db("zoom, BlurLayer rgba", dict(DB_C, BlurLayer="rgba", BlurLength=6),
        input="hash_holdout"),
    db("zoom, BlurLayer rgba.red",
        dict(DB_C, BlurLayer="rgba.red", BlurLength=6),
        input="hash_alpha_ramp"),
    # holdout: the held samples are left out and the walk goes on, up to
    # the centre (rounded to a pixel); the divisor stays the same
    db("zoom, holdout alpha", dict(DB_C, BlurLength=6, holdout="rgba.alpha"),
        input="hash_holdout"),
    db("zoom, holdout red, samples 3",
        {"BlurLength": 6, "BlurCenter": [10.4, 19.7], "Samples": 3,
         "holdout": "rgba.red"}, input="hash_holdout"),
    db("zoom, holdout alpha, length 20",
        {"BlurLength": 20, "BlurCenter": [12.6, 14.5],
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    db("zoom, UseTarget", dict(DB_C, BlurLength=6, UseTarget=True)),
    db("zoom, PixelAspect 2", dict(DB_C, BlurLength=6, PixelAspect=2)),
    # Quality: the blur of the Source made Quality times smaller (its whole
    # part), with Length and Center divided by it, enlarged; an odd Quality
    # on both axes and with a centre (an even one is a documented difference)
    db("zoom, length 13, Quality 2.7",
        dict(DB_C, BlurLength=13, Quality=2.7)),
    db("zoom, length 13, Quality 3", dict(DB_C, BlurLength=13, Quality=3)),
    db("zoom, length -6, Quality 3.5",
        dict(DB_C, BlurLength=-6, Quality=3.5)),
    db("zoom, length 0, Quality 3", dict(DB_C, BlurLength=0, Quality=3)),
    db("radial, length 20, Quality 3",
        dict(DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=3)),
    db("linear, Quality 3, samples 2",
        dict(DB_LIN, BlurAngle=30, Quality=3, Samples=2)),
    db("linear, length 9, angle 100, Quality 3",
        dict(DB_LIN, BlurLength=9, BlurAngle=100, Quality=3)),
    # Quality 3 with each option: Holdout, Pixel Offset, mix and mask, a
    # channel that is not blurred, a Source smaller than the format (the
    # centre shifted by 1.5 pixels, see _db_params())
    # (RGB only: the alpha, not blurred, is the other documented difference)
    db("zoom, holdout alpha, Quality 3",
        dict(DB_C, BlurLength=6, holdout="rgba.alpha", Quality=3),
        input="hash_holdout", channels="rgb"),
    db("zoom, pixeloffset 2, Quality 3",
        dict(DB_C, BlurLength=6, pixeloffset=2, Quality=3)),
    db("zoom, mix 0.5, Quality 3",
        dict(DB_C, BlurLength=6, Quality=3, mix=.5)),
    db("zoom, mask, Quality 3", dict(DB_C, BlurLength=6, Quality=3),
        input=None, nuke_inputs=["hash", "mask"],
        clips={"Source": "hash", "Mask": "mask"}),
    db("zoom, mask inverted", dict(DB_C, BlurLength=6, invert_mask=True),
        input=None, nuke_inputs=["hash", "mask"],
        clips={"Source": "hash", "Mask": "mask"}),
    db("zoom, alpha not blurred, Quality 3",
        dict(DB_C, BlurLength=6, Quality=3), input="hash_alpha_ramp"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    db("zoom, alpha not blurred, Quality 3, RGB",
        dict(DB_C, BlurLength=6, Quality=3), input="hash_alpha_ramp",
        channels="rgb"),
    # (the pixels in the reference's region of definition: DirBlur's is
    # larger, the maintainer's decision of 2026-12-11, and outside of it the
    # blur of the boxes beyond the Source shows, where the reference's is cut)
    db("zoom, Source smaller than the format, Quality 3",
        {"BlurCenter": [16, 16], "Quality": 3}, input="element",
        channels="rgb", region=(1, 1, 20, 29)),
    # pixeloffset: the first samples count as black
    db("zoom, pixeloffset 1", dict(DB_C, BlurLength=6, pixeloffset=1)),
    # (centre (-6.3, -9.6), not (10, 20): ties and the row of the centre, as
    # for "zoom, samples 64")
    db("zoom, pixeloffset 2.5, samples 2",
        {"BlurLength": 6, "pixeloffset": 2.5, "Samples": 2,
         "BlurCenter": [-6.3, -9.6]}),
    # a pixel closer to the centre than one step is its own first sample, as
    # any pixel: black with Pixel Offset 1 (the centre between pixels), but
    # kept at the centre, which has no direction
    db("zoom, pixeloffset 1, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": 6, "pixeloffset": 1}),
    # (one step is a third of a pixel: only (10, 20) is that close)
    db("zoom, pixeloffset 1, samples 3, centre between pixels",
        {"BlurCenter": [10.2, 20.1], "BlurLength": 6, "pixeloffset": 1,
         "Samples": 3}, region=(9, 19, 12, 22)),
    # and a negative Pixel Offset adds its samples to it (the reference adds
    # none: documented below), on row 20, a horizontal ray
    db("zoom, pixeloffset -2, centre between pixels",
        {"BlurCenter": [10.5, 20], "BlurLength": 6, "pixeloffset": -2},
        region=(8, 20, 14, 21)),
    # with a negative Length, the pixels near the centre are blurred like the
    # others: Pixel Offset 1 does not make them black, -2 adds samples (the
    # four pixels around the centre)
    db("zoom, length -6, pixeloffset 1, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": -6, "pixeloffset": 1},
        region=(10, 20, 12, 22)),
    db("zoom, length -6, pixeloffset -2, centre between pixels",
        {"BlurCenter": [10.5, 20.5], "BlurLength": -6, "pixeloffset": -2},
        region=(10, 20, 12, 22)),
    # and the pixel at the centre is kept
    db("zoom, length -6, pixeloffset 1, at the centre",
        dict(DB_C, BlurLength=-6, pixeloffset=1), region=(9, 19, 12, 22)),
    # on a vertical ray, Pixel Offset 1 makes both pixels near the centre
    # black
    db("zoom, pixeloffset 1, centre between pixels on its column",
        {"BlurCenter": [10, 20.5], "BlurLength": 6, "pixeloffset": 1},
        region=(9, 19, 12, 23)),
    # (on the row of the centre, the reference gives the pixel just left of
    # the centre the value of the pixel nearest the centre: documented below)
    db("zoom, length -6, centre between pixels on its row",
        {"BlurCenter": [10.5, 20], "BlurLength": -6}, region=(8, 20, 14, 21)),
    db("zoom, pixeloffset 1, centre between pixels on its row",
        {"BlurCenter": [10.5, 20], "BlurLength": 6, "pixeloffset": 1},
        region=(8, 20, 14, 21)),
    db("zoom, centre between pixels on its row, past the middle",
        {"BlurCenter": [10.6, 20], "BlurLength": 6}, region=(8, 20, 14, 21)),
    # Outside of its box, the reference's Source repeats its edges, which the
    # channels that are not blurred keep: RGB only
    db("zoom, Source smaller than the format",
        {"BlurCenter": [16, 16]}, input="element", channels="rgb"),
    # --- Radial
    db("radial, defaults", dict(DB_RAD, BlurCenter=[10.5, 20.5]),
        input="hash_holdout"),
    db("radial, length 20", dict(DB_RAD, BlurLength=20,
                                  BlurCenter=[10.5, 20.5])),
    db("radial, length 8, samples 3",
        dict(DB_RAD, BlurLength=8, Samples=3, BlurCenter=[16.5, 16.5]),
        input="ramp"),
    # The vertical line through a centre on a whole pixel (#560; the
    # reference's turn of it is documented below, not copied)
    db("radial, centre on a whole pixel",
        dict(DB_RAD, BlurLength=20, BlurCenter=[16, 16])),
    db("radial, centre on a whole pixel, length 2, PixelAspect 2",
        dict(DB_RAD, BlurLength=2, BlurCenter=[16, 16], PixelAspect=2)),
    # Centres on whole and quarter pixels, where many samples are ties (the
    # nearest pixel is half-way between two)
    db("radial, centre on a whole pixel, length 30, samples 2",
        dict(DB_RAD, BlurLength=30, BlurCenter=[16, 12], Samples=2)),
    db("radial, centre on quarter pixels, length 180",
        dict(DB_RAD, BlurLength=180, BlurCenter=[16.25, 16.75])),
    db("radial, centre on quarter pixels, length 90",
        dict(DB_RAD, BlurLength=90, BlurCenter=[15.75, 16.75])),
    db("radial, length 0", dict(DB_RAD, BlurLength=0,
                                 BlurCenter=[10.5, 20.5])),
    # beyond a turn: the samples go on turning
    db("radial, length 400",
        dict(DB_RAD, BlurLength=400, BlurCenter=[16.5, 16.5])),
    db("radial, samples 64",
        dict(DB_RAD, BlurLength=5, Samples=64, BlurCenter=[16.5, 16.5])),
    # Far from the centre, the samples are asin(1 / distance) apart
    db("radial, centre top left",
        dict(DB_RAD, BlurLength=10, BlurCenter=[-20.2, 50.6])),
    db("radial, centre bottom left, length 20, samples 2",
        dict(DB_RAD, BlurLength=20, BlurCenter=[-30, -30], Samples=2)),
    db("radial, BlurLayer rgba.red",
        dict(DB_RAD, BlurLayer="rgba.red", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    db("radial, holdout alpha",
        dict(DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             holdout="rgba.alpha"), input="hash_holdout"),
    db("radial, UseTarget",
        dict(DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             UseTarget=True)),
    db("radial, pixeloffset 2",
        dict(DB_RAD, BlurLength=10, BlurCenter=[10.5, 20.5],
             pixeloffset=2)),
    db("radial, length 20, PixelAspect 1.5",
        dict(DB_RAD, BlurLength=20, BlurCenter=[10.5, 20.5],
             PixelAspect=1.5)),
    db("radial, length 20, Quality 2",
        dict(DB_RAD, BlurLength=20, BlurCenter=[21, 41], Quality=2)),
    db("radial, Source smaller than the format",
        dict(DB_RAD, BlurLength=10, BlurCenter=[16, 16]), input="element",
        channels="rgb"),
    # --- Linear
    db("linear, defaults", DB_LIN, input="hash_holdout"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    db("linear, defaults, RGB", DB_LIN, input="hash_holdout",
        channels="rgb"),
    db("linear, length 5, angle 45",
        dict(DB_LIN, BlurLength=5, BlurAngle=45)),
    db("linear, length 3.5, angle 0, samples 2",
        dict(DB_LIN, BlurLength=3.5, BlurAngle=0, Samples=2)),
    db("linear, length 6, angle -110",
        dict(DB_LIN, BlurLength=6, BlurAngle=-110), input="ramp"),
    db("linear, angle 270", dict(DB_LIN, BlurAngle=270)),
    db("linear, length 0", dict(DB_LIN, BlurLength=0),
        input="hash_alpha_ramp"),
    db("linear, length 0.4", dict(DB_LIN, BlurLength=.4),
        input="hash_alpha_ramp"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    db("linear, length 0.4, RGB", dict(DB_LIN, BlurLength=.4),
        input="hash_alpha_ramp", channels="rgb"),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    db("linear, length 100", dict(DB_LIN, BlurLength=100, BlurAngle=30.3)),
    db("linear, samples 64", dict(DB_LIN, BlurLength=3, Samples=64)),
    # The channels that are not blurred keep the Source (the reference's: the
    # left edge of the format, documented below)
    db("linear, alpha not blurred", DB_LIN, input="hash_alpha_ramp"),
    # (the blurred channels only, here and below: the channels that are not
    # blurred are a documented difference)
    db("linear, alpha not blurred, RGB", DB_LIN, input="hash_alpha_ramp",
        channels="rgb"),
    # (angle 120.3, not 120: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    db("linear, alpha not blurred, length 10, angle 120.3",
        dict(DB_LIN, BlurLength=10, BlurAngle=120.3), input="hash_alpha_ramp"),
    db("linear, alpha not blurred, length 10, angle 120.3, RGB",
        dict(DB_LIN, BlurLength=10, BlurAngle=120.3), input="hash_alpha_ramp",
        channels="rgb"),
    db("linear, BlurLayer rgba", dict(DB_LIN, BlurLayer="rgba"),
        input="hash_alpha_ramp"),
    db("linear, BlurLayer rgba.red", dict(DB_LIN, BlurLayer="rgba.red"),
        input="hash_alpha_ramp"),
    db("linear, BlurLayer rgba.red, R", dict(DB_LIN, BlurLayer="rgba.red"),
        input="hash_alpha_ramp", channels="r"),
    db("linear, BlurLayer alpha", dict(DB_LIN, BlurLayer="alpha"),
        input="hash_alpha_ramp"),
    db("linear, BlurLayer alpha, A", dict(DB_LIN, BlurLayer="alpha"),
        input="hash_alpha_ramp", channels="a"),
    db("linear, BlurLayer none", dict(DB_LIN, BlurLayer="none"),
        input="hash_alpha_ramp"),
    db("linear, holdout alpha", dict(DB_LIN, holdout="rgba.alpha"),
        input="hash_holdout"),
    # (RGB only: the alpha, not blurred, is a documented difference)
    db("linear, holdout alpha, RGB", dict(DB_LIN, holdout="rgba.alpha"),
        input="hash_holdout", channels="rgb"),
    db("linear, pixeloffset 2", dict(DB_LIN, pixeloffset=2)),
    # UseTarget: the direction from the centre to the target
    db("linear, UseTarget",
        dict(DB_LIN, UseTarget=True, BlurCenter=[20, 10], target=[3, 30])),
    # The default centre and target, (320, 240) and (480, 240): to the right
    # (#561)
    db("linear, UseTarget, defaults", dict(DB_LIN, UseTarget=True),
        **DB_DEFPOS),
    # Target on Center: no direction, no blur (the reference's: every channel
    # is the left edge of the format, documented below)
    db("linear, UseTarget, Target on Center",
        dict(DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16]),
        input="hash_alpha_ramp"),
    db("linear, UseTarget, Target on Center, samples 4, Quality 2, "
        "PixelAspect 2",
        dict(DB_LIN, UseTarget=True, BlurCenter=[5, 25], target=[5, 25],
             Samples=4, Quality=2, PixelAspect=2), input="hash_alpha_ramp"),
    # PixelAspect: the blur is done with pixels this many times wider
    db("linear, UseTarget, PixelAspect 2",
        dict(DB_LIN, UseTarget=True, BlurCenter=[10, 20], target=[25, 3],
             PixelAspect=2)),
    db("linear, PixelAspect 0.5",
        dict(DB_LIN, BlurAngle=30, PixelAspect=.5)),
    db("linear, Quality 2, samples 2",
        dict(DB_LIN, BlurAngle=30, Quality=2, Samples=2)),
    # --- The region of definition (bbox) of each Type: the Source grown
    # by the blur, for Length 0, 5 and 100, Use Target, Quality, centres
    # inside and outside, and Sources smaller and larger than the format
    db_rod("zoom, defaults", {}, **DB_DEFPOS),
    db_rod("zoom, length 0", {"BlurLength": 0}),
    db_rod("zoom, length 100", {"BlurLength": 100}, **DB_DEFPOS),
    db_rod("zoom, centre bottom left, length 10.7",
            {"BlurLength": 10.7, "BlurCenter": [-50, -30]}),
    db_rod("zoom, centre 320.6,240.4",
            {"BlurCenter": [320.6, 240.4]}),
    db_rod("zoom, centre 100,80, length 10, Quality 2",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 2}),
    db_rod("zoom, centre 100,80, length 10, Quality 3",
            {"BlurLength": 10, "BlurCenter": [100, 80], "Quality": 3}),
    db_rod("zoom, length 0, Quality 4", {"BlurLength": 0, "Quality": 4}),
    db_rod("zoom, Source smaller than the format, Quality 3",
            {"BlurCenter": [16, 16], "Quality": 3}, input="element"),
    db_rod("zoom, length 0.4", {"BlurLength": .4, "BlurCenter": [40, 8]}),
    db_rod("zoom, Source smaller than the format",
            {"BlurCenter": [16, 16]}, input="element"),
    db_rod("zoom, Source smaller than the format, centre 0.5,1.4",
            {"BlurCenter": [.5, 1.4]}, input="element"),
    db_rod("zoom, Source larger than the format", {"BlurCenter": [16, 16]},
            **_DB_BIG),
    db_rod("radial, defaults", DB_RAD, **DB_DEFPOS),
    db_rod("radial, length 0", dict(DB_RAD, BlurLength=0)),
    db_rod("radial, length 100, centre 100.3,7.8",
            dict(DB_RAD, BlurLength=100, BlurCenter=[100.3, 7.8])),
    db_rod("radial, Quality 3.5",
            dict(DB_RAD, BlurCenter=[16, 16], Quality=3.5)),
    db_rod("radial, Source smaller than the format",
            dict(DB_RAD, BlurCenter=[16, 16]), input="element"),
    db_rod("radial, Source larger than the format",
            dict(DB_RAD, BlurCenter=[16, 16]), **_DB_BIG),
    db_rod("linear, defaults", DB_LIN),
    db_rod("linear, length 0", dict(DB_LIN, BlurLength=0)),
    db_rod("linear, length 100, angle 30",
            dict(DB_LIN, BlurLength=100, BlurAngle=30)),
    db_rod("linear, angle 0", dict(DB_LIN, BlurAngle=0)),
    db_rod("linear, angle 90", dict(DB_LIN, BlurAngle=90)),
    db_rod("linear, angle 270", dict(DB_LIN, BlurAngle=270)),
    db_rod("linear, angle -110, length 7.5",
            dict(DB_LIN, BlurAngle=-110, BlurLength=7.5)),
    db_rod("linear, length 100, Quality 2",
            dict(DB_LIN, BlurLength=100, Quality=2)),
    db_rod("linear, PixelAspect 0.5", dict(DB_LIN, PixelAspect=.5)),
    db_rod("linear, UseTarget, defaults", dict(DB_LIN, UseTarget=True),
            **DB_DEFPOS),
    db_rod("linear, UseTarget, length 100",
            dict(DB_LIN, UseTarget=True, BlurLength=100,
                 BlurCenter=[10, 20], target=[25, 3])),
    db_rod("linear, UseTarget, Target on Center",
            dict(DB_LIN, UseTarget=True, BlurCenter=[16, 16],
                 target=[16, 16])),
    db_rod("linear, Source smaller than the format", DB_LIN,
            input="element"),
    db_rod("linear, Source larger than the format", DB_LIN, **_DB_BIG),
    # --- Negative Length: Zoom away from the centre, Radial clockwise,
    # Linear as with the positive length
    db("zoom, length -5", dict(DB_C, BlurLength=-5)),
    db("zoom, length -2.5, samples 2",
        {"BlurLength": -2.5, "BlurCenter": [16.5, 16.5], "Samples": 2}),
    # with a holdout: not more than Length rows above the pixel (rounded
    # down) and below it (rounded up)
    db("zoom, length -5.5, holdout alpha",
        {"BlurLength": -5.5, "BlurCenter": [16.3, 15.6],
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # a negative Length with a holdout and Samples 2 (centre x 16.31, not
    # 16.3, where a few samples of the walk fall exactly half-way between two
    # pixels, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    db("zoom, length -6, holdout alpha, samples 2",
        {"BlurLength": -6, "BlurCenter": [16.31, 15.6], "Samples": 2,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    db("radial, length -20", dict(DB_RAD, BlurLength=-20,
                                   BlurCenter=[10.5, 20.5])),
    db("radial, length -10, centre top left",
        dict(DB_RAD, BlurLength=-10, BlurCenter=[-20.2, 50.6])),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    db("linear, length -5, angle 30.3",
        dict(DB_LIN, BlurLength=-5, BlurAngle=30.3)),
    db("linear, length -5, UseTarget, Target on Center",
        dict(DB_LIN, BlurLength=-5, UseTarget=True, BlurCenter=[16, 16],
             target=[16, 16]), input="hash_alpha_ramp"),
    db_rod("zoom, length -5", {"BlurLength": -5, "BlurCenter": [16, 16]}),
    db_rod("zoom, length -10.7, centre bottom left",
            {"BlurLength": -10.7, "BlurCenter": [-50.5, -30.7]}),
    db_rod("zoom, length -5, centre 320.6,240.4",
            {"BlurLength": -5, "BlurCenter": [320.6, 240.4]}),
    db_rod("zoom, length -10, centre 100,80, Quality 2",
            {"BlurLength": -10, "BlurCenter": [100, 80], "Quality": 2}),
    db_rod("radial, length -20", dict(DB_RAD, BlurLength=-20,
                                       BlurCenter=[40, 8])),
    db_rod("linear, length -12, angle 120",
            dict(DB_LIN, BlurLength=-12, BlurAngle=120)),
    # --- Lengths and Samples beyond the sliders, fractional Samples (the
    # samples are 1 / Samples apart; below 1, one per pixel)
    db("linear, length 2000", dict(DB_LIN, BlurLength=2000, BlurAngle=30)),
    db_rod("linear, length 2000, angle 30",
            dict(DB_LIN, BlurLength=2000, BlurAngle=30)),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, samples 100", dict(DB_LIN, BlurLength=2, Samples=100),
        tolerance=1.8e-3),
    db("zoom, samples 2.5", dict(DB_C, BlurLength=5, Samples=2.5)),
    db("zoom, samples 0.5", dict(DB_C, BlurLength=5, Samples=.5)),
    db("radial, samples 1.5",
        dict(DB_RAD, BlurLength=20, BlurCenter=[16.5, 16.5], Samples=1.5)),
    # far from the centre, the samples are one pixel of arc apart only where
    # that is less than a degree
    db("radial, centre top left, samples 1.01",
        dict(DB_RAD, BlurLength=10, BlurCenter=[-20.2, 50.6], Samples=1.01)),
    db("linear, samples 1.5", dict(DB_LIN, BlurAngle=30, Samples=1.5)),
    # --- Pixel Aspect: negative mirrors the blur horizontally
    db("zoom, PixelAspect -2", dict(DB_C, BlurLength=6, PixelAspect=-2)),
    db("radial, PixelAspect -0.5",
        dict(DB_RAD, BlurLength=20, BlurCenter=[16.5, 16.5],
             PixelAspect=-.5)),
    # (angle 30.3, not 30: a step of exactly half a pixel puts the samples on
    # ties, whose rounding is not compared: the maintainer's decision,
    # 2026-12-10)
    db("linear, PixelAspect -1",
        dict(DB_LIN, BlurAngle=30.3, PixelAspect=-1)),
    db("linear, UseTarget, PixelAspect -2",
        dict(DB_LIN, UseTarget=True, BlurCenter=[20, 10], target=[3, 30],
             PixelAspect=-2)),
    # --- Quality below 1 is 1
    db("zoom, Quality 0.5", dict(DB_C, BlurLength=6, Quality=.5)),
    # --- pixeloffset: negative adds samples before the pixel (not on a row
    # past it), as many as or more than the samples blacks them all
    db("zoom, pixeloffset -1", {"BlurLength": 5, "BlurCenter": [16, 16],
                                 "pixeloffset": -1}),
    db("zoom, pixeloffset -5.5", {"BlurLength": 5, "BlurCenter": [16.3, 15.6],
                                   "pixeloffset": -5.5}),
    db("zoom, pixeloffset 10", dict(DB_C, BlurLength=5, pixeloffset=10)),
    # --- Length 0 keeps the pixel, whatever pixeloffset and holdout are;
    # shorter than one step, Zoom takes one sample, the pixel
    db("zoom, length 0, pixeloffset 1", dict(DB_C, BlurLength=0,
                                              pixeloffset=1)),
    db("zoom, length 0.5, holdout alpha",
        dict(DB_C, BlurLength=.5, holdout="rgba.alpha"),
        input="hash_holdout"),
    db("zoom, length 1, pixeloffset 1", dict(DB_C, BlurLength=1,
                                              pixeloffset=1)),
    # --- The other holdout channels and BlurLayer options
    db("zoom, holdout green", dict(DB_C, BlurLength=6, holdout="rgba.green")),
    db("zoom, holdout blue", dict(DB_C, BlurLength=6, holdout="rgba.blue")),
    db("zoom, BlurLayer alpha", dict(DB_C, BlurLayer="alpha", BlurLength=6),
        input="hash_alpha_ramp"),
    db("zoom, BlurLayer none", dict(DB_C, BlurLayer="none", BlurLength=6),
        input="hash_alpha_ramp"),
    db("zoom, BlurLayer rgba.green",
        dict(DB_C, BlurLayer="rgba.green", BlurLength=6),
        input="hash_alpha_ramp"),
    db("radial, BlurLayer rgba",
        dict(DB_RAD, BlurLayer="rgba", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    db("radial, BlurLayer alpha",
        dict(DB_RAD, BlurLayer="alpha", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    db("radial, BlurLayer none",
        dict(DB_RAD, BlurLayer="none", BlurLength=10,
             BlurCenter=[10.5, 20.5]), input="hash_alpha_ramp"),
    db("linear, BlurLayer rgba.blue", dict(DB_LIN, BlurLayer="rgba.blue"),
        input="hash_alpha_ramp"),
    db("linear, BlurLayer rgba.blue, B",
        dict(DB_LIN, BlurLayer="rgba.blue"), input="hash_alpha_ramp",
        channels="b"),
    # --- The region of definition does not depend on PixelAspect, holdout,
    # pixeloffset or Samples; Radial grows with any Length above 0
    db_rod("zoom, PixelAspect 2, holdout, pixeloffset 2, samples 3",
            {"BlurCenter": [16, 16], "PixelAspect": 2,
             "holdout": "rgba.alpha", "pixeloffset": 2, "Samples": 3}),
    db_rod("radial, PixelAspect 2, pixeloffset 2, samples 3",
            dict(DB_RAD, BlurCenter=[16, 16], PixelAspect=2, pixeloffset=2,
                 Samples=3)),
    db_rod("radial, length 0.5", dict(DB_RAD, BlurLength=.5,
                                       BlurCenter=[16, 16])),
    # --- holdout with a negative Length and pixeloffset: the samples before
    # the pixel count (as many more are taken); the holdout does not stop
    # the walk on them
    db("zoom, length -5, holdout alpha, pixeloffset -8",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "pixeloffset": -8,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    db("zoom, length -2, holdout alpha, pixeloffset -3",
        {"BlurLength": -2, "BlurCenter": [10.4, 19.7], "pixeloffset": -3,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # --- negative Length and pixeloffset: the samples before the pixel go
    # towards the centre, not past the row Length - 1 beyond it
    db("zoom, length -5, pixeloffset -10",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "pixeloffset": -10}),
    db("zoom, length -2, pixeloffset -10",
        {"BlurLength": -2, "BlurCenter": [10.4, 19.7], "pixeloffset": -10}),
    # --- PixelAspect 0 is 1e-6 (the reference's samples read column 0:
    # documented below)
    db("zoom, PixelAspect 0",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": 0}),
    db("zoom, length -5, PixelAspect 0",
        {"BlurLength": -5, "BlurCenter": [16.3, 15.6], "PixelAspect": 0}),
    db("zoom, holdout alpha, PixelAspect 0",
        dict(DB_C, BlurLength=6, PixelAspect=0, holdout="rgba.alpha"),
        input="hash_holdout"),
    db("radial, PixelAspect 0",
        dict(DB_RAD, BlurLength=20, BlurCenter=[16.3, 15.6], PixelAspect=0)),
    db("radial, centre on a pixel, PixelAspect 0",
        dict(DB_RAD, BlurLength=20, BlurCenter=[16, 16], PixelAspect=0)),
    db("linear, PixelAspect 0", dict(DB_LIN, BlurAngle=30, PixelAspect=0)),
    # --- holdout: the walk goes on past the centre, and stops on the first
    # row one pixel or more past it (a centre between two rows), also with a
    # negative PixelAspect or pixeloffset
    db("zoom, holdout alpha, centre between rows",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "holdout": "rgba.alpha"},
        input="hash_holdout"),
    db("zoom, holdout alpha, PixelAspect -1",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": -1,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    db("zoom, holdout alpha, PixelAspect -0.5",
        {"BlurLength": 6, "BlurCenter": [10.4, 19.7], "PixelAspect": -.5,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    db("zoom, holdout alpha, pixeloffset -3",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "pixeloffset": -3,
         "holdout": "rgba.alpha"}, input="hash_holdout"),
    # (Length 6.1, not 6: Length times Samples is not a whole number, where
    # the reference takes one sample fewer)
    db("zoom, holdout red, length 6.1, pixeloffset -1, samples 3",
        {"BlurLength": 6.1, "BlurCenter": [10.4, 19.7], "pixeloffset": -1,
         "Samples": 3, "holdout": "rgba.red"}, input="hash_holdout"),
    # a pixel closer to the centre than one step is its own first sample, as
    # any pixel: a held one is replaced by the walk (the reference keeps it:
    # documented below), on the four pixels around the centre
    db("zoom, holdout alpha, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5],
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    db("zoom, holdout alpha, pixeloffset -2, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5], "pixeloffset": -2,
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    # (and black with Pixel Offset 1, held or not)
    db("zoom, holdout alpha, pixeloffset 1, centre between pixels",
        {"BlurLength": 6, "BlurCenter": [10.5, 20.5], "pixeloffset": 1,
         "holdout": "rgba.alpha"}, input="hash_holdout",
        region=(10, 20, 12, 22)),
    # --- Up to the limit of 32768 samples per pixel (above it, the samples
    # are spread, by design; the reference has no limit)
    # Radial far from the centre: about 28000 and 30000 samples per pixel,
    # one pixel of arc apart divided by Samples
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("radial, length 360, samples 4, centre 1100 pixels away",
        dict(DB_RAD, BlurLength=360, Samples=4, BlurCenter=[-1100, 16]),
        tolerance=3.2e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("radial, length 360, samples 3, centre far bottom right",
        dict(DB_RAD, BlurLength=360, Samples=3,
             BlurCenter=[1131.7, -1090.2]),
        tolerance=3.3e-5),
    # Many samples, just under the limit: Zoom 32000 per pixel, Radial 10000
    # and 32401
    db("zoom, length 1000, samples 32, centre far away",
        {"BlurLength": 1000, "Samples": 32, "BlurCenter": [-5000, -5000]}),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("radial, length 360, samples 27.775",
        dict(DB_RAD, BlurLength=360, Samples=27.775, BlurCenter=[16.3, 15.6]),
        tolerance=1.5e-4),
    # (tolerance: rounding of sums of about 32000 samples per pixel, as for
    # Samples 27.775 above; formerly an accepted difference, #579)
    db("radial, length 360, samples 90",
        dict(DB_RAD, BlurLength=360, Samples=90, BlurCenter=[16.3, 15.6]),
        tolerance=1.5e-4),
    # Linear with alpha blurred, on opaque white, at the end of the sliders
    # (20000 samples) and just under the limit (32000): here the mean of ones
    # is 1, where the reference's differs from 1 by up to 1.5e-4 (the
    # tolerances below)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, length 200, samples 10, alpha blurred",
        dict(DB_LIN, BlurLength=200, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=1.6e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, length 200, samples 27.775, alpha blurred",
        dict(DB_LIN, BlurLength=200, Samples=27.775, BlurLayer="rgba"), input="white",
        tolerance=6.5e-5),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, length 200, samples 100, alpha blurred",
        dict(DB_LIN, BlurLength=200, Samples=100, BlurLayer="rgba"), input="white",
        tolerance=1.6e-4),
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, length 1000, samples 10, alpha blurred",
        dict(DB_LIN, BlurLength=1000, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=9.8e-5),
    db("linear, length 1000, samples 32, alpha blurred",
        dict(DB_LIN, BlurLength=1000, Samples=32, BlurLayer="rgba"), input="white"),
    # (and without a direction, Target on Center: no blur; the reference's
    # left edge is white too)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, UseTarget, Target on Center, length 200, samples 10, "
        "alpha blurred",
        dict(DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16],
             BlurLength=200, Samples=10, BlurLayer="rgba"), input="white",
        tolerance=1.6e-5),
    # (on orange)
    # (tolerance: rounding, the maintainer's decision of 2026-12-10, no
    # bit-exact match)
    db("linear, UseTarget, Target on Center, length 200, samples 100, "
        "alpha blurred, orange",
        dict(DB_LIN, UseTarget=True, BlurCenter=[16, 16], target=[16, 16],
             BlurLength=200, Samples=100, BlurLayer="rgba"), input="orange",
        tolerance=1.6e-4),
    # --- Zoom with a Pixel Aspect of 0.01
    db("zoom, PixelAspect 0.01",
        {"BlurLength": 5, "BlurCenter": [16.3, 15.6], "PixelAspect": .01}),
    # --- The region of definition: a negative Length shorter than 1, a
    # negative pixeloffset, PixelAspect 0
    db_rod("zoom, length -0.7", {"BlurLength": -.7,
                                  "BlurCenter": [-3.5, -2.5]}),
    db_rod("zoom, length -0.4", {"BlurLength": -.4,
                                  "BlurCenter": [40.7, 8.2]}),
    db_rod("zoom, length -5, pixeloffset -60",
            {"BlurLength": -5, "BlurCenter": [16, 16], "pixeloffset": -60}),
    db_rod("linear, PixelAspect 0", dict(DB_LIN, PixelAspect=0)),
]

CASES += [
    # a mask outside [0, 1] (#557)
    db("zoom, mask -0.5 to 1.5, Quality 3",
        dict(DB_C, BlurLength=6, Quality=3),
        input=None, nuke_inputs=["hash", "mask_beyond"],
        clips={"Source": "hash", "Mask": "mask_beyond"}),
    # Fringe, and with Invert Mask on the raw mask (see cases/Grade.py)
    db("zoom, samples 3, fringe on a mask",
        dict(DB_C, BlurLength=6, Samples=3, fringe=True),
        input=None, nuke_inputs=["hash", "mask"],
        clips={"Source": "hash", "Mask": "mask"}),
    db("zoom, samples 3, fringe on an inverted mask, mix 0.5, mask -0.5 to "
        "1.5 in the middle",
        dict(DB_C, BlurLength=6, Samples=3, fringe=True, invert_mask=True,
             mix=.5),
        input=None, nuke_inputs=["hash", "mask_beyond_middle"],
        clips={"Source": "hash", "Mask": "mask_beyond_middle"}),
]

# Known differences (see common.py and README.md): issue -> [(case name, twin)].
KNOWN = {
    DOCUMENTED: [
        # DirBlur does not copy these behaviours of the reference:
        # - Linear with a Length gives each channel that is not blurred (alpha,
        #   by default) the Source value at the left edge of the format, pixel
        #   (x1 of the format, y), on the same row, clamped to the format;
        #   DirBlur keeps the Source there, as Zoom and Radial do (DirBlur
        #   had the rule from the commit "DirBlur2: the reference's defaults,
        #   edges, region of definition and pixels" until "DirBlur2: no copy of
        #   three reference defects"). Measured on hash and hash_alpha_ramp (32
        #   x 32): with the defaults, 650 of the 1024 pixels differ, in alpha
        #   only, by up to 1 (the Source's alpha against that of x = 0); with
        #   alpha not blurred (Length 0.4, or 10 at 120.3 degrees), 992 pixels
        #   (all but column 0), by up to 0.0303; with BlurLayer rgba.red,
        #   alpha, none or rgba.blue, the 992 pixels in each channel not
        #   blurred, by up to 0.966; with Holdout alpha (few samples, the
        #   quality check), DirBlur is at max 1, mean 0.190 from the reference
        #   at Samples 100, the reference at 0.135, 0.0308, and at the same
        #   Samples 650 pixels differ, in alpha, by up to 1. Each case has its
        #   twin (that of Holdout alpha compares equal); the blurred channels
        #   also have their strict cases ("..., RGB", "BlurLayer rgba.red, R",
        #   "BlurLayer alpha, A", "BlurLayer rgba.blue, B"). With 650 or 992
        #   of the 1024 pixels past the tolerance, these twins catch only
        #   gross failures (NaN, inf, or a value past the bound). This is a
        #   defect: a channel that is not blurred is meant to pass through
        #   unchanged, as it does in the reference with Zoom and Radial, and
        #   the left edge of the format has nothing to do with the pixel.
        ("DirBlurWrapper linear, defaults", twin(657, 1.1)),
        ("DirBlurWrapper linear, length 0.4", twin(1002, 0.031)),
        ("DirBlurWrapper linear, alpha not blurred", twin(1002, 0.031)),
        ("DirBlurWrapper linear, alpha not blurred, length 10, angle 120.3",
         twin(1002, 0.031)),
        ("DirBlurWrapper linear, BlurLayer rgba.red", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer alpha", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer none", twin(1002, 0.97)),
        ("DirBlurWrapper linear, BlurLayer rgba.blue", twin(1002, 0.97)),
        ("DirBlurWrapper linear, holdout alpha",
         dict(twin(657, 1.1), quality=None)),
        # - At a Quality above 1, the channels that are not blurred keep the
        #   Source; the reference's wrapper (DirBlurWrapper, the node of its
        #   menu) passes them through its shrink and enlargement as well, so
        #   they come back as the bilinear enlargement of the box means. For
        #   example, with Zoom, Length 6, centre (10, 20) and Quality 3 on
        #   hash_alpha_ramp (alpha not blurred), the alpha differs most on the
        #   first and last rows: on y = 0 the reference gives 0.0215 to 0.0508
        #   and DirBlur 0 to 0.0303 (the Source); on y = 29 to 31 the
        #   reference is lower, by up to 0.0108 (at (31, 31): 0.9892 against
        #   1). On y = 1 to 28, x = 0 and x = 29 to 31 differ by at most 7e-4,
        #   and the other pixels match. The blurred channels match (the RGB
        #   twin of this case passes). This is a defect: the channels that are
        #   not blurred are meant to pass through unchanged, as they do in the
        #   reference at Quality 1; the wrapper changes them only as a side
        #   effect of resizing the whole image (DirBlur never had it).
        #   Measured: 240 of the 1024 pixels differ, in alpha, by up to 0.0215;
        #   the case has its twin (the RGB case is strict).
        ("DirBlurWrapper zoom, alpha not blurred, Quality 3",
         twin(243, 0.022)),
        # - Linear, Use Target with Target on Center (no direction): every
        #   channel of every pixel is that left-edge pixel, (x1 of the format,
        #   y), its only sample; DirBlur does not blur (no direction: the
        #   Source; DirBlur had the rule from the commit "DirBlur2: negative
        #   Length, fractional Samples, no hard limits; fixes" until "DirBlur2:
        #   no copy of three reference defects"). Measured: with Length 6 or
        #   -5, 992 of the 1024 pixels differ (column 0 is its own left edge),
        #   by up to 0.966; at Quality 2 with Pixel Aspect 2 and 4 samples,
        #   DirBlurBare 992 pixels, by up to 0.966, and DirBlur all 1024
        #   pixels, by up to 0.486 (the shrink and enlargement change every
        #   pixel, more than a tenth of the range of the values): that case
        #   has no twin; the others have theirs, which, with 992 of the 1024
        #   pixels past the tolerance, catch only gross failures. This is a
        #   defect: with no direction there is nothing to blur along, and a
        #   blur of length 0 leaves the image as it is, where the reference
        #   replaces it with the format's left column.
        ("DirBlurWrapper linear, UseTarget, Target on Center",
         twin(1002, 0.97)),
        ("DirBlurWrapper linear, length -5, UseTarget, Target on Center",
         twin(1002, 0.97)),
        # (and, at Quality 2, the shift of DirBlurWrapper below)
        ("DirBlurWrapper linear, UseTarget, Target on Center, samples 4, "
         "Quality 2, PixelAspect 2", None),
        # - Pixel Aspect 0: a sample that moves horizontally has no finite x
        #   (its step in x is divided by 0) and reads column 0 (x = 0) of the
        #   Source; DirBlur takes 1e-6, the limit of a small Pixel Aspect
        #   (DirBlur had the rule from the commit "DirBlur2: negative Length,
        #   fractional Samples, no hard limits; fixes" until "DirBlur2: no copy
        #   of three reference defects"). Measured: Zoom, Length 6: 958 of the
        #   1024 pixels differ, by up to 0.871 in R; with Holdout alpha, 936,
        #   by up to 0.966; few samples (the quality check, against the
        #   reference at Samples 100): Zoom, Length -5, DirBlur at max 0.588,
        #   mean 0.135 (the reference at 0.0966, 0.0247); Radial, 0.965, 0.344
        #   (0.0240, 0.00248), with the centre on a pixel 0.965, 0.342 (0.0271,
        #   0.00330); Linear, 0.282, 0.0642 (0.183, 0.0568). At the same
        #   Samples, Zoom, Length -5, 1021 of the 1024 pixels differ, by up to
        #   0.600; Radial all 1024 pixels, by up to 0.965 (most of the range
        #   of the values), so that case has no twin; with the centre on a
        #   pixel, 1023. The other cases have their twins (those of Zoom,
        #   Length -5 and Radial with the centre on a pixel compare equal, a
        #   flat image being as far from the converged render). Most pixels are
        #   past the tolerance, so these twins catch only gross failures;
        #   Linear has a quality twin. This is a defect: a Pixel Aspect of 0
        #   has no meaning of its own, its limit is that of a small Pixel
        #   Aspect, and column 0 of the Source is not that limit.
        ("DirBlurWrapper zoom, PixelAspect 0", twin(968, 0.88)),
        ("DirBlurWrapper zoom, length -5, PixelAspect 0",
         dict(twin(1023, 0.61), quality=None)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect 0", twin(946, 0.97)),
        ("DirBlurWrapper radial, PixelAspect 0", None),
        ("DirBlurWrapper radial, centre on a pixel, PixelAspect 0",
         dict(twin(1023, 0.97), quality=None)),
        ("DirBlurWrapper linear, PixelAspect 0", quality_twin(0.11, 0.0079)),
        # - With Zoom and a negative Pixel Offset, the reference adds as many
        #   samples beyond each pixel, but drops those on a row farther from
        #   the centre than the pixel's row and, with a negative Length, those
        #   past the row Length - 1 beyond the centre, so the added samples
        #   show only on near-horizontal rays. DirBlur keeps every added
        #   sample; like the reference, it divides by the number of samples
        #   with a Pixel Offset of 0, so the result can be brighter than the
        #   Source. The row rule depends on the orientation: rotating the input
        #   by 90 degrees changes the result, not just its position. For
        #   example, on a white solid with Zoom, Length 5 and Pixel Offset -2,
        #   a pixel 200 rows above the centre is 1 in the reference and 1.4 in
        #   DirBlur (DirBlur had the row rule from the commit "DirBlur2:
        #   negative Length, fractional Samples, no hard limits; fixes" until
        #   "DirBlur2: no copy of the row rules of Pixel Offset and Holdout").
        #   Measured on hash (32 x 32, centre (16, 16)): Pixel Offset -1, 637
        #   of the 1024 pixels differ, by up to 0.897 in G (at (16, 15): 0.379
        #   against 1.276); -5.5, 814, by up to 4.17; Length -5 and Pixel
        #   Offset -10, 37, by up to 0.628 (at (16, 14): 1.207 against 1.834);
        #   Length -2 and -10, 143, by up to 3.07. Each case has its twin;
        #   those of Pixel Offset -1 and -5.5, with most pixels past the
        #   tolerance, catch only gross failures.
        ("DirBlurWrapper zoom, pixeloffset -1", twin(644, 0.9)),
        ("DirBlurWrapper zoom, pixeloffset -5.5", twin(823, 4.2)),
        ("DirBlurWrapper zoom, length -5, pixeloffset -10", twin(39, 0.63)),
        ("DirBlurWrapper zoom, length -2, pixeloffset -10", twin(145, 3.1)),
        # - Zoom, on the row of a centre that is not on a whole pixel (a
        #   horizontal ray): the reference gives the pixel just left of the
        #   centre the Source value of the pixel nearest the centre (its own
        #   up to half-way, that of the pixel to its right past it), whatever
        #   the Length, its sign and the Pixel Offset. DirBlur treats it as
        #   any pixel that close: with a positive Length it is its only
        #   sample, black with a Pixel Offset of 1 or more, and with a
        #   negative Length it is blurred. On the hash input, the Source is
        #   (0.323, 0.621, 0.304) at (10, 20) and (0, 0.621, 0.391) at
        #   (11, 20). With Length -6 and centre (10.5, 20), (10, 20) is
        #   (0.323, 0.621, 0.304) in the reference and (0.263, 0.632, 0.609)
        #   in DirBlur, while (11, 20), as close to the centre, is
        #   (0.328, 0.632, 0.464) in both. With Length 6 and Pixel Offset 1,
        #   (10, 20) is (0.323, 0.621, 0.304) in the reference and black in
        #   DirBlur, and (11, 20) is black in both. With Length 6 and centre
        #   (10.6, 20), (10, 20) is (0, 0.621, 0.391) in the reference and
        #   its Source in DirBlur: the default Length and Pixel Offset show
        #   it too. The same at centres (10.4, 20), (10.9, 20) and (16.5, 15),
        #   with Length -2, Pixel Offset -2, 0 and 1, with a Holdout, and in
        #   DirBlurWrapper at Quality 1. It is not a tie-break: it holds off
        #   the middle of the two pixels. On a vertical ray (centres
        #   (10, 20.4), (10, 20.5) and (10, 20.6), Length 6 and -6, Pixel
        #   Offset 0 and 1) and off the row (centres (10.5, 20.2) and
        #   (10.5, 20.5)), the reference treats both pixels near the centre
        #   as DirBlur does. It is a defect: on the row of the centre only,
        #   and on one side of the centre only, a pixel takes the value of
        #   another pixel (issue #602; DirBlur never had the rule). Measured
        #   on the region (8, 20)-(14, 21), 6 pixels: one pixel differs,
        #   (10, 20), in 3 channels with Length -6 (by up to 0.304 in B: the
        #   reference 0.304, DirBlur 0.609) and with Pixel Offset 1 (0.621
        #   in G against 0), in 2 with centre (10.6, 20) (0.323 in R: the
        #   reference 0, DirBlur 0.323). Each case has its twin, which
        #   allows that pixel.
        ("DirBlurWrapper zoom, length -6, centre between pixels on its row",
         twin(3, 0.31)),
        ("DirBlurWrapper zoom, pixeloffset 1, centre between pixels on its "
         "row",
         twin(3, 0.63)),
        ("DirBlurWrapper zoom, centre between pixels on its row, past the "
         "middle",
         twin(3, 0.33)),
        # - With Zoom and a Holdout, the reference goes on smearing past the
        #   centre to replace held samples, and stops on the first row one
        #   pixel or more past the centre, so on a horizontal ray it never
        #   stops before the edge of the image; with a negative Length, it
        #   stops Length rows above (rounded down) or below (rounded up) the
        #   pixel. DirBlur stops at the same distances measured along the ray.
        #   The row stop depends on the ray's orientation, and is asymmetric
        #   between up and down. For example, with Holdout R on rendertest.sh's
        #   dirblurhw input, a pixel on a horizontal ray smears on past the
        #   held pixels to the green in the reference (0.5 in G), and DirBlur
        #   stops one pixel past the centre (0). The cases with a negative
        #   Pixel Offset also show the row rule above. At a Quality above 1,
        #   the same row stop shows in the shrunk image: with DirBlurWrapper,
        #   Zoom, Length 6, centre (10, 20), Holdout alpha and Quality 3 on the
        #   hash_holdout input. The case has one sample per pixel, so it is
        #   judged against the reference at Samples 100, in RGB (the alpha, not
        #   blurred, is the Quality difference above): DirBlur is at a
        #   distance of 0.492 (max; the reference's 0.762) and 0.0701
        #   (mean) from it, the reference at Samples 1 at 0.762 and 0.0554. At
        #   Quality 3 the alpha of the shrunk image is a box mean, and a box is
        #   free only if none of its columns is a multiple of 5 and none of its
        #   rows is 4 modulo 5: about 84 % of the shrunk pixels are held. The
        #   walk then often finds nothing before DirBlur's stop, one pixel
        #   past the centre, where the reference's row stop lets it go on. For
        #   example, at (19, 19), G: the reference 0.264, DirBlur 0, the
        #   reference at Samples 100 0.383; in G, 28 pixels are 0 in DirBlur
        #   and above 0.1 in the reference. (DirBlur had the row stop from the
        #   commit "DirBlur2: Holdout stop row, Radial far from the centre,
        #   single-precision sums", and for a negative Length from "DirBlur2:
        #   negative Length, fractional Samples, no hard limits; fixes", until
        #   "DirBlur2: no copy of the row rules of Pixel Offset and Holdout".)
        #   Measured on hash_holdout (32 x 32): Length -5, Pixel Offset -8, 307
        #   of the 1024 pixels differ, by up to 0.870 in B (at (9, 11): 1.261
        #   against 0.391); Length -2, Pixel Offset -3, 261, by up to 1.85;
        #   Pixel Offset -3, 794, by up to 2.62; Holdout red, Length 6.1, Pixel
        #   Offset -1, Samples 3, 106, by up to 0.188. The cases with few
        #   samples, against the reference at Samples 100 (DirBlur's distance,
        #   max and mean, then the reference's at the same Samples): Holdout
        #   alpha 0.481, 0.0347 (0.481, 0.0325); Holdout red, Samples 3, 0.360,
        #   0.00870 (0.360, 0.00600); Length 20, 0.533, 0.0420 (0.826, 0.0337);
        #   Length -5.5, 0.482, 0.0504 (0.314, 0.0403); Length -6, Samples 2,
        #   0.548, 0.0364 (0.123, 0.0195); Holdout green 0.903, 0.00683 (0.188,
        #   0.00577); blue 0.898, 0.00784 (0.155, 0.00537); centre between rows
        #   0.498, 0.0361 (0.498, 0.0354); Pixel Aspect -1 0.498, 0.0358
        #   (0.498, 0.0355); -0.5 0.545, 0.04189 (0.848, 0.04185);
        #   DirBlurWrapper at Quality 3, 0.492, 0.0701 (0.763, 0.0554). Each
        #   case has its twin.
        ("DirBlurWrapper zoom, holdout alpha", quality_twin(1e-05, 0.0024)),
        ("DirBlurWrapper zoom, holdout red, samples 3",
         quality_twin(1e-05, 0.0029)),
        ("DirBlurWrapper zoom, holdout alpha, length 20",
         quality_twin(1e-05, 0.0088)),
        ("DirBlurWrapper zoom, length -5.5, holdout alpha",
         quality_twin(0.18, 0.011)),
        ("DirBlurWrapper zoom, length -6, holdout alpha, samples 2",
         quality_twin(0.45, 0.018)),
        ("DirBlurWrapper zoom, holdout green", quality_twin(0.76, 0.0012)),
        ("DirBlurWrapper zoom, holdout blue", quality_twin(0.78, 0.0026)),
        ("DirBlurWrapper zoom, holdout alpha, centre between rows",
         quality_twin(1e-05, 0.00076)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect -1",
         quality_twin(1e-05, 0.00035)),
        ("DirBlurWrapper zoom, holdout alpha, PixelAspect -0.5",
         quality_twin(1e-05, 4.2e-05)),
        ("DirBlurWrapper zoom, length -5, holdout alpha, pixeloffset -8",
         twin(311, 0.87)),
        ("DirBlurWrapper zoom, length -2, holdout alpha, pixeloffset -3",
         twin(264, 1.9)),
        ("DirBlurWrapper zoom, holdout alpha, pixeloffset -3", twin(802, 2.7)),
        ("DirBlurWrapper zoom, holdout red, length 6.1, pixeloffset -1, "
         "samples 3",
         twin(108, 0.19)),
        ("DirBlurWrapper zoom, holdout alpha, Quality 3",
         quality_twin(1e-05, 0.016)),
        # - DirBlurWrapper (the node of the reference's menu) with an even
        #   Quality q moves its result half a pixel to the right, on x only:
        #   after its shrink and enlargement, a ramp r = x comes back as x -
        #   0.5 at q = 2 and 4, but as x at q = 3, and a ramp r = y comes back
        #   as y at every q. DirBlur stays centred on both axes (the output
        #   pixel x reads the shrunk image at (x + 0.5) / q - 0.5). A defect:
        #   the y axis and the odd q are centred, and nothing moves the blur by
        #   half a pixel along x only (DirBlur never had it: the commit
        #   "DirBlur2: Quality renders the blur on a smaller image" centres the
        #   enlargement on both axes). These cases also show the centre shift
        #   below. Measured, few samples, against the reference at Samples 100
        #   (DirBlur, then the reference at the same Samples, max and mean):
        #   Zoom, Length 13, Quality 2.7, 0.155, 0.0193 (0.177, 0.0170);
        #   Radial, Length 20, Quality 2, 0.183, 0.0103 (0.0249, 0.00337);
        #   Linear, Quality 2, Samples 2, 0.129, 0.0209 (0.152, 0.0147). Each
        #   case has its twin.
        ("DirBlurWrapper zoom, length 13, Quality 2.7",
         quality_twin(1e-05, 0.0025)),
        ("DirBlurWrapper radial, length 20, Quality 2",
         quality_twin(0.17, 0.0073)),
        ("DirBlurWrapper linear, Quality 2, samples 2",
         quality_twin(1e-05, 0.0066)),
        # - Radial, on the vertical line through the centre (vx = 0, or vx
        #   times PixelAspect = 0, but not at the centre): the reference turns
        #   the pixel as if it were pi / 2 = 1.5708 pixels right of that line.
        #   It takes vxs = pi / 2 in place of vx * PixelAspect, so that the
        #   distance to the centre is r = sqrt(vy^2 + pi^2 / 4) and the start
        #   angle atan(vy / (pi / 2)), not +-90 degrees; the samples are at the
        #   centre plus r (cos, sin) of that angle plus k steps (x divided by
        #   PixelAspect). For a pixel 10 rows above the centre, r = 10.12 and
        #   the start angle is 81.1 degrees: its first sample, which is the
        #   pixel itself everywhere else, reads the pixel 2 columns to the
        #   right (r cos = 1.57, rounded), and the whole column is a seam.
        #   DirBlur turns that pixel from +-90 degrees, at its distance |vy|
        #   (DirBlur had the rule from the commit "DirBlur2: the reference's
        #   defaults, edges, region of definition and pixels" until "DirBlur2:
        #   Radial turns the pixels on the centre's column from themselves").
        #   It is a defect: a distance in pixels stands for an angle, on one
        #   column only. Few samples: judged against the reference at Samples
        #   100, which has the rule too (DirBlur's distance, max and mean,
        #   then the reference's at the same Samples): with centre (16, 16) and
        #   Length 20, 0.636, 0.0120 (0.0720, 0.00898); with Length 2 and Pixel
        #   Aspect 2, 0.936, 0.0232 (0.224, 0.0155); with centre (16, 12),
        #   Length 30 and Samples 2, 0.495, 0.00608 (0.0255, 0.00356); at
        #   Quality 3 (centre (21, 41), column 7 of the image made 3 times
        #   smaller), 0.265, 0.0111 (0.0261, 0.00259). Each case has its
        #   twin.
        ("DirBlurWrapper radial, centre on a whole pixel",
         quality_twin(0.6, 0.0032)),
        ("DirBlurWrapper radial, centre on a whole pixel, length 2, "
         "PixelAspect 2",
         quality_twin(0.75, 0.0082)),
        ("DirBlurWrapper radial, centre on a whole pixel, length 30, samples "
         "2",
         quality_twin(0.5, 0.0027)),
        ("DirBlurWrapper radial, length 20, Quality 3",
         quality_twin(0.26, 0.009)),
        # - Zoom with a positive Length: in the reference, a pixel closer to
        #   the centre than one step (its distance d times Samples below 1, so
        #   that its sample count floor(d * Samples) is 0) is its only sample:
        #   a Pixel Offset of 1 or more makes it black (but the pixel at the
        #   centre, d = 0, is kept), a negative Pixel Offset adds no samples to
        #   it, and a Holdout does not apply to it (a held pixel keeps its
        #   Source); with a Length times Samples below 1, the whole image is
        #   the Source whatever Pixel Offset and Holdout are. These are jumps
        #   at the radius 1 / Samples with no meaning of their own, from the
        #   floor count. DirBlur takes max(1, floor(d * Samples)) samples, the
        #   first one the pixel itself, and treats the pixel as any other: a
        #   negative Pixel Offset adds its samples (divided by the 1 sample
        #   without them), and a Holdout replaces a held pixel by the walk
        #   towards the centre; only the pixel at the centre, which has no
        #   direction, keeps itself, and Length 0 is no blur (DirBlur had the
        #   reference's rules from the commits "DirBlur2: negative Length,
        #   fractional Samples, no hard limits; fixes" and "DirBlur2: the
        #   Linear divisor, exact sums of integer images, no fused
        #   multiply-adds, a limit of 32768 samples", and their Pixel Offset 1
        #   part from "DirBlur2: Pixel Offset makes the pixels near the centre
        #   black", until "DirBlur2: Zoom treats the pixels near the centre as
        #   any other"). For example, with centre (10.5, 20), Length 6 and
        #   Pixel Offset -2, (10, 20) is (0.323, 0.621, 0.304) in the reference
        #   (its Source) and 2.24 in G in DirBlur (3 samples); with Holdout
        #   alpha and centre (10.5, 20.5) on hash_holdout, (10, 21) is 0.710 in
        #   R in the reference (held, kept) and 0 in DirBlur (no free sample
        #   before the walk stops, one pixel past the centre); with Pixel
        #   Offset -2 too, 0.217 in B against 2.13. Measured: with Pixel Offset
        #   -2, 2 of the 6 compared pixels differ, by up to 1.62 in G; with
        #   Holdout alpha, 2 of 4, by up to 0.710; with both, 3 of 4, by up to
        #   1.91. Each case has its twin.
        ("DirBlurWrapper zoom, pixeloffset -2, centre between pixels",
         twin(4, 1.7)),
        ("DirBlurWrapper zoom, holdout alpha, centre between pixels",
         twin(3, 0.71)),
        ("DirBlurWrapper zoom, holdout alpha, pixeloffset -2, centre between "
         "pixels",
         twin(3, 2.0)),
        # - Zoom and Radial at a Quality above 1: the reference places its
        #   centre in pixel indices (pixel (x, y) sampled at (x, y)) and
        #   divides that position by q, the whole part of Quality. Its wrapper
        #   (DirBlurWrapper) then blurs the image q times smaller around index
        #   C / q, whose pixel covers q (C / q) to q (C / q) + q at full size:
        #   the blur is centred at C + q / 2 in OFX coordinates (pixel x covers
        #   x to x + 1), (q - 1) / 2 pixels up and to the right of the centre C
        #   + 0.5 it is given; its inner DirBlur alone (DirBlurBare's
        #   reference) centres at C / q + 0.5, (q - 1) / (2 q) pixels up and to
        #   the right of DirBlurBare's (C + 0.5) / q. DirBlur centres the
        #   shrunk blur at the same place as the full one: the centre c (OFX)
        #   divided by q, at the index c / q - 0.5 of the image q times smaller
        #   (DirBlur had the reference's rule, the index centre divided by q,
        #   from the commit "DirBlur2: negative Length, fractional Samples, no
        #   hard limits; fixes" for DirBlurBare and "DirBlur2: Quality renders
        #   the blur on a smaller image" for DirBlur, whose Quality hint said
        #   "within (Quality - 1) / 2 pixels up and to the right", until
        #   "DirBlur2: Quality keeps the blur centred where it is"). It is a
        #   defect: a lower Quality moves the blur. Few samples: judged against
        #   the reference at Samples 100, at its own centre, with Length 13 and
        #   centre (10, 20) DirBlur is at max 0.265, mean 0.01927 from it at
        #   Quality 3 (the reference at the same Samples: 0.265, 0.01924); with
        #   Length -6 at Quality 3.5, 0.211, 0.0274 (0.183, 0.0259);
        #   DirBlurBare with Length 13 at Quality 2.7, 0.532, 0.0397 (0.297,
        #   0.0369), with Radial, Length 20 and centre (21, 41) at Quality 2,
        #   0.141, 0.0140 (0.0688, 0.00891). The cases of the options at
        #   Quality 3 move their reference centre by the 1 pixel instead
        #   (_DB_Q3_OPTIONS). The Radial region at Quality 3.5 follows the
        #   centre: the reference's starts at (-14, -14) in DirBlurWrapper,
        #   DirBlur's at (-11, -11), 3 pixels inside (both end at (44, 44));
        #   DirBlurBare's is (-32, -32, 43, 43), the reference's (-33, -33,
        #   44, 44), one pixel inside on every side: all its 4 values differ,
        #   but by 1 pixel on a region 77 pixels wide, a tight bound, so it has
        #   a twin too. Each case has its twin.
        ("DirBlurWrapper zoom, length 13, Quality 3",
         quality_twin(1e-05, 3e-05)),
        ("DirBlurWrapper zoom, length -6, Quality 3.5",
         quality_twin(0.03, 0.0016)),
        ("DirBlurWrapper radial, Quality 3.5, RoD", value_twin(3.1)),
        # - Zoom with a negative Length, the region of definition: the
        #   reference's grows the box of the Source and the centre (towards the
        #   bottom left from c - 0.5, the index of the pixel whose centre it
        #   is; towards the top right from c) by the length L plus its whole
        #   part, rounded outwards, one pixel less towards the bottom left and
        #   one more towards the top right: x1 = ceil(min(x1, c - 0.5) - L) + 1
        #   - floor(L), x2 = floor(max(x2, c) + L) + floor(L) + 1, the same
        #   along y. With a negative Length the samples go away from the
        #   centre, so a pixel outside of the box of the Source and the centre
        #   reads the Source only within the reach of the samples (L, or the
        #   samples that a negative Pixel Offset adds): the reference's pixels
        #   beyond that are black. DirBlur's region is that box grown by the
        #   reach, rounded down, plus one pixel, on every side, so it is
        #   smaller where the reference's is twice the length, and it still
        #   holds every pixel that DirBlur fills (DirBlur had the reference's
        #   region as a lower bound from the commit "DirBlur2: the Zoom region
        #   of definition holds every pixel it fills" until "DirBlur2: the Zoom
        #   region of definition with a negative Length is the one it fills").
        #   Measured on hash (32 x 32; the reference's region, then
        #   DirBlur's): Length -5, centre (16, 16), (-9, -9, 43, 43) and (-6,
        #   -6, 38, 38); Length -10.7, centre (-50.5, -30.7), (-70, -50, 53,
        #   53) and (-62, -43, 43, 43); Length -5, centre (320.6, 240.4), (-9,
        #   -9, 331, 251) and (-6, -6, 329, 248); Length -10, centre (100, 80),
        #   Quality 2, in DirBlurWrapper (-20, -20, 122, 102) and (-14, -14,
        #   116, 96), in DirBlur (-9, -9, 61, 51) and (-6, -6, 58, 48). Where
        #   the reach is larger than twice the length (Length -0.7 and -0.4, or
        #   Pixel Offset -60), DirBlur's region encloses the reference's. Each
        #   case has a twin with a tolerance just above its largest side
        #   difference, 3 to 10 pixels on regions 44 to 140 pixels wide.
        ("DirBlurWrapper zoom, length -5, RoD", value_twin(5.1)),
        ("DirBlurWrapper zoom, length -10.7, centre bottom left, RoD",
         value_twin(11.0)),
        ("DirBlurWrapper zoom, length -5, centre 320.6,240.4, RoD",
         value_twin(3.1)),
        ("DirBlurWrapper zoom, length -10, centre 100,80, Quality 2, RoD",
         value_twin(6.1)),
        # - Radial with a Pixel Aspect other than 1, the region of definition:
        #   the reference's is the box of the circle around the centre through
        #   the farthest corner of the Source, whatever Pixel Aspect is, but
        #   its samples, like DirBlur's, lie on an ellipse (x divided by Pixel
        #   Aspect at the same distance): at Pixel Aspect 2 its region is wider
        #   than what its samples fill, and lower than it, which cuts its blur
        #   above and below. DirBlur's region is the box of the ellipse
        #   through that corner (DirBlur had the circle from the commit
        #   "DirBlur2: the reference's defaults, edges, region of definition
        #   and pixels" until "DirBlur2: the Linear and Radial regions of
        #   definition follow Pixel Aspect"). Measured, Pixel Aspect 2, Pixel
        #   Offset 2, Samples 3, centre (16, 16) on hash: the reference (-7,
        #   -7, 39, 39), DirBlur (-2, -21, 35, 54), 5 and 4 pixels inside
        #   along x, 14 and 15 outside along y. The case has its twin, at a
        #   tolerance of 5.1.
        ("DirBlurWrapper radial, PixelAspect 2, pixeloffset 2, samples 3, RoD",
         value_twin(5.1))],
}

# Parameter order (test_param_order.py).
PARAM_NAMES = PARAM_DIRBLUR_NAMES
