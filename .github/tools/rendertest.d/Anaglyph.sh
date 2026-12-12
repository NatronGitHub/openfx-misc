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
)
