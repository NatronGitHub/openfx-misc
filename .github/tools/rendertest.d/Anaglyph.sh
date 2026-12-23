# shellcheck shell=bash
# The renders of Anaglyph, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Anaglyph's red is the luminance of the left view (0.2126*4 = 0.8504 for view 0, 3.1496 for
    # view 1), green and blue that of the right view.
    "Anaglyph default views|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=0.8504,3.1496,3.1496,1||-i Source=default --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||-i Source=default views=1,0 --frames 4 --window 0,0,8,8"
    "Anaglyph views 7 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||-i Source=default views=7,0 --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 1|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,3.1496,3.1496,1||-i Source=default views=1,1 --frames 4 --window 0,0,8,8"
    "Anaglyph views 1 0 one view|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=0.8504,0.8504,0.8504,1||--ofx14 -i Source=default views=1,0 --frames 4 --window 0,0,8,8"

    # Three views (hostDemo --views): view 2 is (0,4,0,1) at frame 4. Anaglyph's red is then
    # 0.7152*4 = 2.8608. SideBySide with views of different sizes: view 2 (center, 32x32 canonical,
    # 30 pixels wide) on the left, then view 1 (right, cyan) from x = 30.
    "Anaglyph 3 views, views 2 0|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=2.8608,0.8504,0.8504,1||--views=left,right,center -i Source=default views=2,0 --frames 4 --window 0,0,8,8"

    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "Anaglyph views 1 0 view params|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=3.1496,0.8504,0.8504,1||--view-params -i Source=default views=1,0 --frames 4 --window 0,0,8,8"
    "Anaglyph 3 views, views 2 0, view params|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=2.8608,0.8504,0.8504,1||--views=left,right,center --view-params -i Source=default views=2,0 --frames 4 --window 0,0,8,8"

    # an infinite colour gives the limit of the colour mix (inf * 0 with the default Amount of Colour 0), not NaN:
    # (inf, -inf, 0.25), the left half of scinf.pfm in both views, has the luminance -inf (0.2125 - 0.7154), so every
    # channel is -inf there. A NaN would leave the means finite.
    "Anaglyph infinite colour|net.sf.openfx.anaglyphPlugin|filter|float|tol=0.001+mean=-inf,-inf,-inf,1||--nonfinite-inputs -i Source=file:scinf.pfm --frames 0"
    # with Amount of Colour 0.5, l (0.5) + c (0.5) is (inf, -inf, -inf) (R: (0.5 - 0.2515) M; B: -0.2515 M + 0.125); with
    # 1, the channels themselves, (inf, -inf, 0.25) (l * 0 is 0)
    "Anaglyph infinite colour, Amount of Colour 0.5|net.sf.openfx.anaglyphPlugin|filter|float|tol=1e-6+mean=inf,-inf,-inf,1||--nonfinite-inputs -i Source=file:scinf.pfm amtcolor=0.5 --frames 0 --window 0,0,1,1"
    "Anaglyph infinite colour, Amount of Colour 1|net.sf.openfx.anaglyphPlugin|filter|float|tol=1e-6+mean=inf,-inf,0.25,1||--nonfinite-inputs -i Source=file:scinf.pfm amtcolor=1 --frames 0 --window 0,0,1,1"
)
