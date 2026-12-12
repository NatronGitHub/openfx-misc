# shellcheck shell=bash
# The renders of OneView, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # The view params (#311), on hostDemo's default input at frame 4: view 0 is (4,0,0,1), view 1
    # (0,4,4,1). With --ofx14, hostDemo has one view (view 0) and the view params change nothing. A
    # view index beyond the host's views (7) is its last view (1).
    "OneView default|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||-i Source=default --frames 4 --window 0,0,8,8"
    "OneView view 1|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||-i Source=default view=1 --frames 4 --window 0,0,8,8"
    "OneView view 7|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||-i Source=default view=7 --frames 4 --window 0,0,8,8"
    "OneView view 1 one view|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default view=1 --frames 4 --window 0,0,8,8"

    # Three views (hostDemo --views): view 2 is (0,4,0,1) at frame 4. Anaglyph's red is then
    # 0.7152*4 = 2.8608. SideBySide with views of different sizes: view 2 (center, 32x32 canonical,
    # 30 pixels wide) on the left, then view 1 (right, cyan) from x = 30.
    "OneView 3 views, view 2|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view=2 --frames 4 --window 0,0,8,8"
    "OneView 3 views, view 7|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view=7 --frames 4 --window 0,0,8,8"

    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "OneView view 1 view params|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default view=1 --frames 4 --window 0,0,8,8"
    "OneView view 1 view params one view|net.sf.openfx.oneViewPlugin|filter|float|mean=4,0,0,1||--view-params --ofx14 -i Source=default view=1 --frames 4 --window 0,0,8,8"
    "OneView 3 views, view 2, view params|net.sf.openfx.oneViewPlugin|filter|float|mean=0,4,0,1||--views=left,right,center --view-params -i Source=default view=2 --frames 4 --window 0,0,8,8"
)
