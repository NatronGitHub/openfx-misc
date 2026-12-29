"""The compatibility cases of CMSTestPattern (net.sf.openfx.CMSTestPattern).

Measured black-box: a 640x480 format of square pixels, whatever the root
format, and a bounding box from 0,0 of 7 x ceil(sqrt(n^3)) by
7 x ceil(n^3 / ceil(sqrt(n^3))) pixels for a cube size n (21x21 for 2,
42x35 for 3, 1274x1267 for the default 32, 3584x3584 for 64; empty for 0):
one patch of 7x7 pixels per entry of the cube, in rows from the bottom
left, entry i = r + n (g + n b) of colour (r, g, b) / (n - 1), and black
after the last entry. The node has no alpha.

The range of cube_size, measured once by hand (not in test_param_ranges.py,
which skips the plug-ins of PARAM_EXCLUDED): a float knob (Array_Knob) of
slider 0 to 32, default 32, without a hard maximum: 33 gives 1330x1330, 100
gives 7000x7000, 444 gives 65492x65492, 445 gives 65716x65709 and 1000 gives
221361x221361; a fraction truncates (2.6 gives the 21x21 of 2), and a
negative value gives a bounding box of height -2^31. Ours is an integer of
slider 0 to 32 and hard range 0 to 444, the largest size whose pattern
stays within 65535 pixels on a side.
"""

from cases.common import case, ofx_id

CASES = []

CMSTESTPATTERN = ofx_id("CMSTestPattern")

# the pattern has square pixels (nuke_par): the same pixels on both sides
_GEN = {"nuke_par": 1., "channels": "rgb"}


def _case(name, size, region, **kwargs):
    knobs = {} if size is None else {"cube_size": size}
    params = {} if size is None else {"cubeSize": size}
    return case("CMSTestPattern " + name, ("CMSTestPattern", knobs),
                (CMSTESTPATTERN, params), region=region,
                **dict(_GEN, **kwargs))


CASES += [
    _case("cube size 2", 2, (0, 0, 24, 24)),
    _case("cube size 3", 3, (0, 0, 45, 38)),
    _case("cube size 4", 4, (0, 0, 60, 60)),
    # the default, 32: the centre of every patch, and the black slots after
    # the last entry
    _case("defaults", None, (3, 3, 1274, 1267, 7)),
    # the regions of definition, in pixels
    _case("defaults, region of definition", None, None, compare="rod",
          channels="rgba"),
    _case("cube size 64, region of definition", 64, None, compare="rod",
          channels="rgba"),
]

# Parameter order (test_param_order.py): the reference's only knob is
# cube_size.
PARAM_EXCLUDED = "one param in common (cube_size)"
