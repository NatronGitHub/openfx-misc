"""The compatibility cases of AppendClip (net.sf.openfx.AppendClip)."""

from cases.common import case, ofx_id

CASES = []

CASES += [
    case("AppendClip defaults", ("AppendClip", {}),
         (ofx_id("AppendClip"), {}), nuke_inputs=["frame", "white"],
         clips={"1": "frame", "2": "white"},
         frames=[0, 1, 25, 26, 27, 40], channels="rgba", tolerance=1e-4),
    case("AppendClip fade in 3", ("AppendClip", {"fadeIn": 3}),
         (ofx_id("AppendClip"), {"fadeIn": 3}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[0, 1, 2, 3, 4, 5], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 4", ("AppendClip", {"dissolve": 4}),
         (ofx_id("AppendClip"), {"crossDissolve": 4}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[20, 22, 24, 25, 26, 28], channels="rgba", tolerance=1e-4),
    # Fades are quadratic ((k/(N+1))^2), the cross-dissolve is a smoothstep
    # of k/(N+1); fades only apply at the start and at the end of the whole
    # sequence (two clips of 26 frames: output frames 1 to 52).
    case("AppendClip fade out 3", ("AppendClip", {"fadeOut": 3}),
         (ofx_id("AppendClip"), {"fadeOut": 3}),
         nuke_inputs=["white", "white"], clips={"1": "white", "2": "white"},
         frames=[26, 27, 49, 50, 51, 52, 53], channels="rgba",
         tolerance=1e-4),
    case("AppendClip fade in 4, fade out 4",
         ("AppendClip", {"fadeIn": 4, "fadeOut": 4}),
         (ofx_id("AppendClip"), {"fadeIn": 4, "fadeOut": 4}),
         nuke_inputs=["white", "white"], clips={"1": "white", "2": "white"},
         frames=[0, 1, 4, 5, 26, 27, 48, 49, 52, 53], channels="rgba",
         tolerance=1e-4),
    case("AppendClip dissolve 4, black to white",
         ("AppendClip", {"dissolve": 4}),
         (ofx_id("AppendClip"), {"crossDissolve": 4}),
         nuke_inputs=["black", "white"], clips={"1": "black", "2": "white"},
         frames=[22, 23, 24, 25, 26, 27], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 1, black to white",
         ("AppendClip", {"dissolve": 1}),
         (ofx_id("AppendClip"), {"crossDissolve": 1}),
         nuke_inputs=["black", "white"], clips={"1": "black", "2": "white"},
         frames=[25, 26, 27], channels="rgba", tolerance=1e-4),
    case("AppendClip first frame 0", ("AppendClip", {"firstFrame": 0}),
         (ofx_id("AppendClip"), {"firstFrame": 0}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[0, 1, 25, 26, 51], channels="rgba", tolerance=1e-4),
    case("AppendClip dissolve 4, fade in 2, fade out 2",
         ("AppendClip", {"dissolve": 4, "fadeIn": 2, "fadeOut": 2}),
         (ofx_id("AppendClip"), {"crossDissolve": 4, "fadeIn": 2,
                                 "fadeOut": 2}),
         nuke_inputs=["frame", "white"], clips={"1": "frame", "2": "white"},
         frames=[1, 2, 3, 24, 47, 48, 49], channels="rgba", tolerance=1e-4),
]

# Parameter order (test_param_order.py).
PARAM_NAMES = {"crossDissolve": "dissolve"}
