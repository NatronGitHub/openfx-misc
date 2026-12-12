"""The compatibility cases of TimeBlur (net.sf.openfx.TimeBlur)."""

from cases.common import TIME, case, ofx_id, retime_post

CASES = []

CASES += [
    # Nuke's knob defaults (knobdefaults.py) are shutteroffset start and
    # shuttercustomoffset 0 (the built-in ones: custom, -0.25). The harness
    # applies them too; they are pinned so that the cases state them.
    case("TimeBlur defaults",
         ("TimeBlur", {"shutteroffset": "start", "shuttercustomoffset": 0.}),
         (ofx_id("TimeBlur"), {}), frames=[10], **TIME),
    case("TimeBlur defaults at fractional times",
         ("TimeBlur", {"shutteroffset": "start", "shuttercustomoffset": 0.}),
         (ofx_id("TimeBlur"), {}), nuke_post=retime_post(0.5),
         frames=[21, 23], ofx_times=[10.5, 11.5], **TIME),
    case("TimeBlur divisions 4, shutter 1, centred",
         ("TimeBlur", {"divisions": 4, "shutter": 1.,
                       "shutteroffset": "centred"}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 1.,
                               "shutterOffset": "Centered"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 3, shutter 1, end",
         ("TimeBlur", {"divisions": 3, "shutter": 1.,
                       "shutteroffset": "end"}),
         (ofx_id("TimeBlur"), {"division": 3, "shutter": 1.,
                               "shutterOffset": "End"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 4, shutter 2, custom offset -0.3",
         ("TimeBlur", {"divisions": 4, "shutter": 2.,
                       "shutteroffset": "custom",
                       "shuttercustomoffset": -.3}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 2.,
                               "shutterOffset": "Custom",
                               "shutterCustomOffset": -.3}),
         frames=[10], **TIME),
    # one division: the input at the current time, whatever the shutter
    case("TimeBlur divisions 1, centred",
         ("TimeBlur", {"divisions": 1, "shutter": 1.,
                       "shutteroffset": "centred"}),
         (ofx_id("TimeBlur"), {"division": 1, "shutter": 1.,
                               "shutterOffset": "Centered"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 1, end",
         ("TimeBlur", {"divisions": 1, "shutter": 1.,
                       "shutteroffset": "end"}),
         (ofx_id("TimeBlur"), {"division": 1, "shutter": 1.,
                               "shutterOffset": "End"}),
         frames=[10], **TIME),
    case("TimeBlur divisions 2, shutter 1, start",
         ("TimeBlur", {"divisions": 2, "shutter": 1.,
                       "shutteroffset": "start"}),
         (ofx_id("TimeBlur"), {"division": 2, "shutter": 1.,
                               "shutterOffset": "Start"}),
         frames=[10], **TIME),
    case("TimeBlur shutter 3",
         ("TimeBlur", {"divisions": 4, "shutter": 3.,
                       "shutteroffset": "start"}),
         (ofx_id("TimeBlur"), {"division": 4, "shutter": 3.,
                               "shutterOffset": "Start"}),
         frames=[10], **TIME),  # hostDemo does not enforce the maximum
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"division": "divisions"}
