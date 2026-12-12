"""The compatibility cases of Shuffle (net.sf.openfx.ShufflePlugin)."""

from cases.common import HEIGHT, WIDTH, case, ofx_id

CASES = []

CASES += [
    case("Shuffle2 defaults", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}), input="Aa", channels="rgba"),
    # Shuffle2's input 0 is B, input 1 is A. By default every channel comes
    # from B (Shuffle passes B through); a disconnected input reads 0, alpha
    # included (#504).
    case("Shuffle2 defaults, two inputs", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=["shuffle_B", "shuffle_A"],
         clips={"A": "shuffle_A", "B": "shuffle_B"}, channels="rgba",
         context="general"),
    case("Shuffle2 defaults, B only", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=["shuffle_B", None],
         clips={"B": "shuffle_B"}, channels="rgba",
         context="general"),
    case("Shuffle2 defaults, A only", ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {}),
         nuke_inputs=[None, "shuffle_A"],
         clips={"A": "shuffle_A"}, channels="rgba",
         context="general"),
    # Every channel from A (0 to 3: A.r to A.a on hosts without the
    # multiplane suites), B connected: the box still has B, which passes its
    # other planes through (version 4); disjoint boxes, so that the union
    # differs from both. Shuffle2 takes fromInput1 only once it has been
    # validated (n.bbox()), hence the nuke_post.
    case("Shuffle2 from A, B connected, RoD is the union",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 0, "outputG": 1,
                                    "outputB": 2, "outputA": 3}),
         nuke_inputs=["kernel", "element"],
         nuke_post="n.bbox(); n['fromInput1'].setValue('A')",
         clips={"A": "element", "B": "kernel"}, channels="rgba",
         context="general", compare="rod", tolerance=1e-6),
    # Only constant outputs (5: 1), B connected: B's box.
    case("Shuffle2 white, B connected, RoD is B's",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 5, "outputG": 5,
                                    "outputB": 5, "outputA": 5}),
         nuke_inputs=["kernel", "element"],
         nuke_post="n['mappings'].setValue([(-1, 'white', 'rgba.' + c)"
                   " for c in ('red', 'green', 'blue', 'alpha')])",
         clips={"A": "element", "B": "kernel"}, channels="rgba",
         context="general", compare="rod", tolerance=1e-6),
    # Only constant outputs and B disconnected: an empty box (the reference's
    # empty box is 0,0-1,1, so column 0 is left out).
    case("Shuffle2 white, B disconnected, empty",
         ("Shuffle2", {}),
         (ofx_id("ShufflePlugin"), {"outputR": 5, "outputG": 5,
                                    "outputB": 5, "outputA": 5}),
         nuke_inputs=[None, "element"],
         nuke_post="n['mappings'].setValue([(-1, 'white', 'rgba.' + c)"
                   " for c in ('red', 'green', 'blue', 'alpha')])",
         clips={"A": "element"}, channels="rgba",
         context="general", region=(1, 0, WIDTH, HEIGHT)),
]

# Parameter order (test_param_order.py).
PARAM_EXCLUDED = (
    "one param in common with Shuffle2 (its mappings are our output "
    "channels; in1, out1 and the others have no param)")
