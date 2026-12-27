"""The compatibility cases of NoOp (net.sf.openfx.NoOpPlugin)."""

from cases.common import VIEWS3, case, ofx_id


def _noop(name, **kwargs):
    """The NoOp case "noop <name>": the image through NoOp on both sides."""
    return case("noop " + name, ("NoOp", {}), (ofx_id("NoOpPlugin"), {}),
                **{"channels": "rgba", "tolerance": 1e-6, **kwargs,
                   "input": name})


def self_tests(images):
    """The self-tests of the images that one case each can check.

    cases/__init__.py adds them to CASES once every module has added its
    images, so that every image gets one, whichever module defines it:
    - an image with a Python function ("py"), or a uniform one (a "color"
      and a hostDemo "solid:" input): the reference's Expression or
      Constant and the PFM file or hostDemo's input give the same pixels;
    - a hostDemo "rod:" input, transparent in OFX, which the cases use
      only for its region of definition: the same region on both sides
      (compare "rod"; the reference's side is opaque black).
    The images of hostDemo's default pattern, which changes with the frame
    and the view, have the cases of CASES below. An image's "noop" dict,
    if any, adds its keys to its case (e.g. a relative tolerance for an
    image of large values).

    Args:
        images: dict, image name -> image (common.IMAGES).

    Returns:
        The cases, in the order of the image names.
    """
    result = []
    for name, image in sorted(images.items()):
        spec = str(image.get("ofx", ""))
        if "py" in image or spec.startswith("solid:"):
            result.append(_noop(name, **image.get("noop", {})))
        elif spec.startswith("rod:"):
            result.append(_noop(name, compare="rod"))
    return result


def missing_self_tests(images, cases):
    """The names of the images that no NoOp case takes as its input.

    Args:
        images: dict, image name -> image (common.IMAGES).
        cases: the NoOp cases.

    Returns:
        The names, sorted.
    """
    return sorted(set(images) - {c.get("input") for c in cases})


CASES = [
    # hostDemo's default pattern: the frame in R ("frame"), the frame times
    # the colour of each view ("views", and "views_n" in three views).
    _noop("frame", frames=[0, 3, 7]),
    _noop("views", views=["left", "right"], frames=[0, 4]),
    # The self-test keeps its 1e-6, tighter than VIEWS3's 1e-4.
    _noop("views_n", **{**VIEWS3, "frames": [0, 4], "tolerance": 1e-6}),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = "Nuke's NoOp has no knobs"
