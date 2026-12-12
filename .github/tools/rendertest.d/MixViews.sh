# shellcheck shell=bash
# The renders of MixViews, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # Anaglyph's red is the luminance of the left view (0.2126*4 = 0.8504 for view 0, 3.1496 for
    # view 1), green and blue that of the right view.
    "MixViews 0.25|net.sf.openfx.mixViewsPlugin|filter|float|mean=3,1,1,1||-i Source=default mix=0.25 --frames 4 --window 0,0,8,8"
    "MixViews 0.25 views 1 0|net.sf.openfx.mixViewsPlugin|filter|float|mean=1,3,3,1||-i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"
    "MixViews 0.25 views 1 0 one view|net.sf.openfx.mixViewsPlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"

    # Three views (hostDemo --views): view 2 is (0,4,0,1) at frame 4. Anaglyph's red is then
    # 0.7152*4 = 2.8608. SideBySide with views of different sizes: view 2 (center, 32x32 canonical,
    # 30 pixels wide) on the left, then view 1 (right, cyan) from x = 30.
    "MixViews 3 views, views 2 1, 0.25|net.sf.openfx.mixViewsPlugin|filter|float|mean=0,4,1,1||--views=left,right,center -i Source=default views=2,1 mix=0.25 --frames 4 --window 0,0,8,8"

    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "MixViews 0.25 views 1 0 view params|net.sf.openfx.mixViewsPlugin|filter|float|mean=1,3,3,1||--view-params -i Source=default views=1,0 mix=0.25 --frames 4 --window 0,0,8,8"
)
