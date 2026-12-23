"""The compatibility cases of ExpressionCImg (net.sf.cimg.CImgExpression)."""

from cases.common import MASKED, case

CASES = []

CASES += [
    case("Expression r, input alpha 0.5 (CImgExpression i)",
         ("Expression", {"expr0": "r", "expr1": "g", "expr2": "b"}),
         ("net.sf.cimg.CImgExpression", {}), input="keymix_A",
         channels="rgba"),
    case("Expression x/32 (CImgExpression x/32)",
         ("Expression", {"expr0": "x/32", "expr1": "x/32", "expr2": "x/32"}),
         ("net.sf.cimg.CImgExpression", {"expression": "x/32"}),
         input="ramp"),
    # CImgExpression's x and y are buffer indices from the lower-left corner of the RoD, at the render
    # scale; X and Y are the full-size pixel coordinates (#297).
    # Outside the element, Nuke's Expression fills the whole format while
    # CImgExpression's RoD is its Source's; compare the element only.
    case("Expression x/32 on an element not at 0,0 (CImgExpression X/32)",
         ("Expression", {"expr0": "x/32", "expr1": "y/32", "expr2": "0"}),
         ("net.sf.cimg.CImgExpression",
          {"expression": "c==0?X/32:c==1?Y/32:0"}),
         input="element", region=(2, 4, 12, 20)),
    # the weight mask x Mix is clamped to [0, 1] (#557)
    case("Expression 1-r, mask -0.5 to 1.5 (CImgExpression 1-i)",
         ("Expression", dict(MASKED, expr0="1-r", expr1="1-g", expr2="1-b")),
         ("net.sf.cimg.CImgExpression", {"expression": "1-i"}),
         nuke_inputs=["checker", "mask_beyond"],
         clips={"Source": "checker", "Mask": "mask_beyond"},
         channels="rgb"),
]
