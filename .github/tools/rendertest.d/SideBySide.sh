# shellcheck shell=bash
# The renders of SideBySide, sourced by rendertest.sh (see the format of its test
# list there).
tests+=(
    # SideBySide: the window is in View 1's half
    "SideBySide default views|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default --frames 4 --window 0,0,8,8"
    "SideBySide views 1 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide swap|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default -s swap --frames 4 --window 0,0,8,8"
    "SideBySide views 1 0 one view|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||--ofx14 -i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"

    # SideBySide vertical, two views of 576 rows: view 2 (cyan) in rows 0-575, a black row 576, then
    # view 1 (red) from row 577, cut at row 1152 (its top row is not shown)
    "SideBySide vertical, last row of view 2|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default vertical=1 --frames 4 --window 0,575,8,576"
    "SideBySide vertical, the row between the views|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,0,0,0||-i Source=default vertical=1 --frames 4 --window 0,576,8,577"
    "SideBySide vertical, second row of view 1|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default vertical=1 --frames 4 --window 0,578,8,579"
    "SideBySide vertical, top row|net.sf.openfx.sideBySidePlugin|filter|float|mean=4,0,0,1||-i Source=default vertical=1 --frames 4 --window 0,1151,8,1152"
    "SideBySide views 7 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||-i Source=default view1=7 view2=0 --frames 4 --window 0,0,8,8"

    # Three views (hostDemo --views): view 2 is (0,4,0,1) at frame 4. Anaglyph's red is then
    # 0.7152*4 = 2.8608. SideBySide with views of different sizes: view 2 (center, 32x32 canonical,
    # 30 pixels wide) on the left, then view 1 (right, cyan) from x = 30.
    "SideBySide 3 views, views 2 0|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left,right,center -i Source=default view1=2 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide 3 views of different sizes, view 2|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left:64x64,right:128x32,center:32x32 -i Source=default view1=2 view2=1 --frames 4 --window 20,20,28,28"
    "SideBySide 3 views of different sizes, view 1|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--views=left:64x64,right:128x32,center:32x32 -i Source=default view1=2 view2=1 --frames 4 --window 40,20,48,28"

    # With --view-params, hostDemo has the view chooser and view pair params, so the plug-ins
    # define them instead of their index fallback; the values are the same view indices.
    "SideBySide views 1 0 view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default view1=1 view2=0 --frames 4 --window 0,0,8,8"
    "SideBySide swap view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,4,1||--view-params -i Source=default -s swap --frames 4 --window 0,0,8,8"
    "SideBySide 3 views, views 2 0, view params|net.sf.openfx.sideBySidePlugin|filter|float|mean=0,4,0,1||--views=left,right,center --view-params -i Source=default view1=2 view2=0 --frames 4 --window 0,0,8,8"
)
