"""The compatibility cases of NoOp (net.sf.openfx.NoOpPlugin)."""

from cases.common import case, ofx_id


def self_tests(images):
    """The self-tests of the images that have a Python function ("py").

    Each checks that the reference's Expression (or Constant) of the image
    and its PFM file give the same pixels. cases/__init__.py adds them to
    CASES once every module has added its images, so that every image with
    a "py" gets one, whichever module defines it. The hostDemo-pattern
    images have no "py" (hostDemo makes their OFX side), so there is no
    function to check: they are covered only by "noop frame" and "noop
    views", which check hostDemo's default pattern ("frame", "views");
    "frame_gb" (the right view of "views"), "views_n" (the same pattern in
    any number of views) and the black "rod:" inputs "vb_box",
    "vb_box_left", "vb_box_beyond" and "vb_box_outside" have no case of
    their own.

    Args:
        images: dict, image name -> image (common.IMAGES).

    Returns:
        The cases, in the order of the image names.
    """
    return [case("noop " + name, ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
                 input=name, channels="rgba", tolerance=1e-6)
            for name, image in sorted(images.items()) if "py" in image]


CASES = [
    case("noop frame", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="frame", frames=[0, 3, 7], channels="rgba", tolerance=1e-6),
    case("noop views", ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
         input="views", views=["left", "right"], frames=[0, 4],
         channels="rgba", tolerance=1e-6),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's NoOp has no knobs"
