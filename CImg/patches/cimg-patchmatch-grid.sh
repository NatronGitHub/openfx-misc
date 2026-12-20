#!/bin/sh
# Patch CImg.h, extracted from the G'MIC sources, so that 2D patch matching (CImg's matchpatch(),
# G'MIC's 'matchpatch' command and the filters built on it: Resynthesize Texture [Patch-Based],
# Inpaint [Multi-Scale], Stylize) can give the same result at each run, whatever the number of
# OpenMP threads. Usage: cimg-patchmatch-grid.sh <CImg.h>
# https://github.com/NatronGitHub/openfx-gmic/issues/396
# Upstream: https://github.com/GreycLab/CImg/issues/520. Remove this patch once CImg has the fix.
#
# _matchpatch() runs its random initialization and its propagation iterations in OpenMP parallel
# regions, each thread seeded from the global generator in the order in which the threads arrive.
# The propagation also reads the matches of the rows that other threads are updating, and the
# patch penalties, which all threads update as they go: with more than one thread, the result
# varied at each run, whatever the seed ('srand').
#
# After the patch, the 2D version reads the grid size from the hook cimg_matchpatch_grid()
# (default 0: CImg's code, unchanged; patches/gmic-matchpatch-grid.sh defines it in gmic.h from
# G'MIC's variable _matchpatch_grid). With grid>0, it splits the image into a grid of at most
# grid x grid tiles (each at least 3 patches and 16 pixels wide and high, so that small images get
# fewer tiles), each swept as CImg sweeps the image, with its own random numbers; each iteration
# goes row by row, the tiles processing one of their rows in parallel. Across the edge of its
# tile, a tile reads the matches of the start of the iteration, and the patch penalties are those
# of the previous row step: the tiles' changes are applied after each step, in tile order. The
# initialization from a guide, the iteration loop and the score update are CImg's. The result
# depends on the grid, the image size and the seed, not on the number of threads. With a 4x4 grid,
# matchpatch and Stylize are up to about 8 % slower than CImg's code (8 threads), and the mean
# patch distance stays within 0.2 % without a penalty, and is lower with one. The 3D version is
# unchanged (its score update has a bug of its own: https://github.com/GreycLab/CImg/issues/521).
#
# It can run before or after the other CImg patches. Running it again on a patched file does
# nothing. The script fails in any other case: the code not found as expected (e.g. after a
# GMICVER bump: then check what upstream changed, and update or remove this patch), or CRLF line
# endings. Only POSIX sh and awk are used, for Linux, macOS and MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issue #396)"
npatched=4

begin="CImg<intT> _matchpatch(const CImg<T>& patch_image,"
end="if (is_matching_score) score.move_to(matching_score);"
two="} else { // 2D version"
init="} else cimg_pragma_openmp(parallel cimg_openmp_if_size(_width,64)) {"
prop="cimg_pragma_openmp(parallel cimg_openmp_if(_width>=(cimg_openmp_sizefactor)*64)) {"

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the CImg sources changed: update or remove patches/cimg-patchmatch-grid.sh (openfx-gmic issue #396)" >&2
  rm -f "$f.patched" "$f.decl" "$f.init" "$f.prop"
  exit 1
}

# counts <file>: "<_matchpatch() functions> <2D branches> <random initializations>
# <propagations> <patched lines>", the last three in the 2D branch of _matchpatch()
counts() {
  awk -v begin="$begin" -v end="$end" -v two="$two" -v init="$init" -v prop="$prop" -v tag="$tag" '
    { t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
    t == begin { fn++; in_fn = 1 }
    in_fn && t == two { tw++; in_2d = 1 }
    in_2d && t == init { i++ }
    in_2d && t == prop { p++ }
    in_fn && index($0, tag) { n++ }
    in_fn && t == end { in_fn = in_2d = 0 }
    END { print fn + 0, tw + 0, i + 0, p + 0, n + 0 }' "$1"
}

case "$f" in
  *CImg.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract CImg.h with LF line endings)"
fi

set -- `counts "$f"`
if [ "$*" = "1 1 0 1 $npatched" ]; then
  echo "$f: patchmatch grid already patched (issue #396)"
  exit 0
fi
[ "$*" = "1 1 1 1 0" ] ||
  fail "expected one _matchpatch() with one 2D branch, its random initialization and its propagation, unpatched; found $1 functions, $2 2D branches, $3 initializations, $4 propagations ($5 patched lines)"

# the grid's state, at the start of the 2D branch
cat > "$f.decl" <<'DECL'
        // openfx-gmic patch (issue #396): 2D patch matching in a grid of tiles, with grid>0.
        // The image is split into gx x gy tiles (at most 'grid' per side, each at least 3 patches
        // and 16 pixels wide and high), one lane per tile. Each lane sweeps its tile as CImg sweeps
        // the image (forward or backward), with its own random numbers (from the seed and the
        // tile, over all iterations). Each iteration goes row by row: at each step, the lanes
        // process one row of their tiles in parallel. Across the edge of its tile, a lane reads the
        // matches of the start of the iteration (a_prev, is_updated_prev). The patch penalties are
        // those of the end of the previous step: the lanes record their changes (lane_ops), which
        // are applied after each step, in tile order. The result depends on the grid, the image
        // size and the seed, not on the number of threads.
#ifndef cimg_matchpatch_grid
#define cimg_matchpatch_grid() 0U
#endif
        const unsigned int grid = cimg_matchpatch_grid();
        const int
          gx = std::max(1,std::min((int)grid,width()/std::max(16,3*(int)patch_width))),
          gy = std::max(1,std::min((int)grid,height()/std::max(16,3*(int)patch_height))),
          nlanes = gx*gy, max_rows = (height() + gy - 1)/gy;
        const bool is_penalized = grid && _patch_penalization!=0 && penalty;
        CImg<intT> a_prev;
        CImg<ucharT> is_updated_prev;
        // (per lane: the changes of the penalties in the current step: 2*offset + 1 for +1,
        // 2*offset for -1)
        CImg<ulongT> lane_ops;
        CImg<uintT> lane_nops;
        CImg<cimg_uint64> lane_rng;
        if (grid) {
          // (two statements: cimg-omp-rand.sh counts the comma expression that CImg uses elsewhere)
          cimg::_rand(); const cimg_uint64 base_rng = cimg::rng();
          lane_nops.assign(nlanes);
          lane_rng.assign(nlanes);
          cimg_forX(lane_rng,k) {
            lane_rng[k] = base_rng + (cimg_uint64)(k + 1)*0x9E3779B97F4A7C15ULL;
            cimg::_rand(&lane_rng[k]);
          }
          if (is_penalized) lane_ops.assign(2*((width() + gx - 1)/gx),1,1,nlanes);
        }
DECL

# the random initialization of the tiles, before CImg's
cat > "$f.init" <<'INIT'
        } else if (grid) // openfx-gmic patch (issue #396): random initialization, tile by tile
          cimg_pragma_openmp(parallel for schedule(dynamic,1) cimg_openmp_if(nlanes>1))
          for (int k = 0; k<nlanes; ++k) {
            cimg_uint64 &rng = lane_rng[k];
            const int tx = k%gx, ty = k/gx;
            for (int y = ty*height()/gy; y<(ty + 1)*height()/gy; ++y)
              for (int x = tx*width()/gx; x<(tx + 1)*width()/gx; ++x) {
                const int
                  cx1 = x<=psizew1?x:(x<width()  - psizew2?psizew1:psizew + x - width()),  cx2 = psizew - cx1 - 1,
                  cy1 = y<=psizeh1?y:(y<height() - psizeh2?psizeh1:psizeh + y - height()), cy2 = psizeh - cy1 - 1,
                  u = (int)cimg::round(cimg::rand(cx1,patch_image.width() - 1 - cx2,&rng)),
                  v = (int)cimg::round(cimg::rand(cy1,patch_image.height() - 1 - cy2,&rng));
                a_map(x,y,0) = u;
                a_map(x,y,1) = v;
                score(x,y) = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                         x - cx1,y - cy1,u - cx1,v - cy1,
                                         u,v,0,allow_identity,cimg::type<float>::inf());
              }
          }
        else cimg_pragma_openmp(parallel cimg_openmp_if_size(_width,64)) {
INIT

# the propagation in the tiles, before CImg's
cat > "$f.prop" <<'PROP'
          if (grid) { // openfx-gmic patch (issue #396): the propagation, in the tiles
            a_prev.assign(a_map);
            is_updated_prev.assign(is_updated);
            cimg_pragma_openmp(parallel cimg_openmp_if(nlanes>1))
            for (int step = 0; step<max_rows; ++step) {
              cimg_pragma_openmp(for schedule(dynamic,1))
              for (int k = 0; k<nlanes; ++k) {
                const int
                  tx = k%gx, ty = k/gx,
                  x0 = tx*width()/gx, x1 = (tx + 1)*width()/gx,
                  y0 = ty*height()/gy, y1 = (ty + 1)*height()/gy;
                lane_nops[k] = 0;
                if (step>=y1 - y0) continue;
                ulongT *const lops = is_penalized?lane_ops.data(0,0,0,k):0;
                unsigned int *const nops = lane_nops._data;
                cimg_uint64 &rng = lane_rng[k];
                const int Y = y0 + step;
                for (int X = x0; X<x1; ++X) {
                  const int
                    x = is_backward?x0 + x1 - 1 - X:X,
                    y = is_backward?y0 + y1 - 1 - Y:Y;
                  if (score(x,y)<=1e-5 || (constraint && guide(x,y,constraint)!=0)) continue;
                  const int
                    cx1 = x<=psizew1?x:(x<width()  - psizew2?psizew1:psizew + x - width()),  cx2 = psizew - cx1 - 1,
                    cy1 = y<=psizeh1?y:(y<height() - psizeh2?psizeh1:psizeh + y - height()), cy2 = psizeh - cy1 - 1,
                    xp = x - cx1,
                    yp = y - cy1;
                  // (the neighbours, from the start of the iteration if another tile holds them)
                  const CImg<intT>
                    &a_left = x>x0?a_map:a_prev, &a_right = x<x1 - 1?a_map:a_prev,
                    &a_up = y>y0?a_map:a_prev, &a_down = y<y1 - 1?a_map:a_prev;
                  const CImg<ucharT>
                    &u_left = x>x0?is_updated:is_updated_prev, &u_right = x<x1 - 1?is_updated:is_updated_prev,
                    &u_up = y>y0?is_updated:is_updated_prev, &u_down = y<y1 - 1?is_updated:is_updated_prev;

                  int best_u = a_map(x,y,0), best_v = a_map(x,y,1), u, v;
                  const float best_score0 = score(x,y);
                  float best_score = best_score0, s;

                  if (is_forward && x>0 && (u_left(x - 1,y)&cmask)) { // Compare with left neighbor
                    u = a_left(x - 1,y,0);
                    v = a_left(x - 1,y,1);
                    if (u>=cx1 - 1 && u<patch_image.width() - 1 - cx2 &&
                        v>=cy1 && v<patch_image.height() - cy2) {
                      s = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                      xp,yp,u + 1 - cx1,v - cy1,
                                      u,v,_patch_penalization,allow_identity,best_score);
                      if (s<best_score) { best_u = u + 1; best_v = v; best_score = s; }
                    }
                  }
                  if (is_forward && y>0 && (u_up(x,y - 1)&cmask)) { // Compare with up neighbor
                    u = a_up(x,y - 1,0);
                    v = a_up(x,y - 1,1);
                    if (u>=cx1 && u<patch_image.width() - cx2 &&
                        v>=cy1 - 1 && v<patch_image.height() - 1 - cy2) {
                      s = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                      xp,yp,u - cx1,v + 1 - cy1,
                                      u,v,_patch_penalization,allow_identity,best_score);
                      if (s<best_score) { best_u = u; best_v = v + 1; best_score = s; }
                    }
                  }
                  if (is_backward && x<width() - 1 && (u_right(x + 1,y)&cmask)) { // Compare with right neighbor
                    u = a_right(x + 1,y,0);
                    v = a_right(x + 1,y,1);
                    if (u>=cx1 + 1 && u<patch_image.width() + 1 - cx2 &&
                        v>=cy1 && v<patch_image.height() - cy2) {
                      s = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                      xp,yp,u - 1 - cx1,v - cy1,
                                      u,v,_patch_penalization,allow_identity,best_score);
                      if (s<best_score) { best_u = u - 1; best_v = v; best_score = s; }
                    }
                  }
                  if (is_backward && y<height() - 1 && (u_down(x,y + 1)&cmask)) { // Compare with bottom neighbor
                    u = a_down(x,y + 1,0);
                    v = a_down(x,y + 1,1);
                    if (u>=cx1 && u<patch_image.width() - cx2 &&
                        v>=cy1 + 1 && v<patch_image.height() + 1 - cy2) {
                      s = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                      xp,yp,u - cx1,v - 1 - cy1,
                                      u,v,_patch_penalization,allow_identity,best_score);
                      if (s<best_score) { best_u = u; best_v = v - 1; best_score = s; }
                    }
                  }

                  float
                    dw = (float)patch_image.width(),
                    dh = (float)patch_image.height();
                  for (unsigned int i = 0; i<nb_randoms; ++i) {
                    u = (int)cimg::round(cimg::rand(std::max((float)cx1,best_u - dw),
                                                    std::min(patch_image.width() - 1.f - cx2,best_u + dw),&rng));
                    v = (int)cimg::round(cimg::rand(std::max((float)cy1,best_v - dh),
                                                    std::min(patch_image.height() - 1.f - cy2,best_v + dh),&rng));
                    if (u!=best_u || v!=best_v) {
                      s = _matchpatch(in_this,in_patch,penalty,patch_width,patch_height,_spectrum,
                                      xp,yp,u - cx1,v - cy1,
                                      u,v,_patch_penalization,allow_identity,best_score);
                      if (s<best_score) { best_u = u; best_v = v; best_score = s; }
                      dw = std::max(5.f,dw*0.5f); dh = std::max(5.f,dh*0.5f);
                    }
                  }

                  if (best_score<best_score0) {
                    if (is_penalized) {
                      const ulongT off = (ulongT)a_map(x,y,0) + (ulongT)a_map(x,y,1)*penalty._width;
                      if (penalty[off]) lops[nops[k]++] = 2*off;
                    }
                    a_map(x,y,0) = best_u;
                    a_map(x,y,1) = best_v;
                    score(x,y) = best_score;
                    is_updated(x,y) = 3;
                  } else is_updated(x,y)&=~nmask;
                  if (is_penalized) {
                    const ulongT off = (ulongT)best_u + (ulongT)best_v*penalty._width;
                    lops[nops[k]++] = 2*off + 1;
                  }
                }
              }
              // Apply the changes of the step, in tile order (a penalty doesn't go below 0, as in CImg).
              cimg_pragma_openmp(single) if (is_penalized)
                for (int k = 0; k<nlanes; ++k) {
                  const ulongT *const lops = lane_ops.data(0,0,0,k);
                  for (unsigned int n = 0; n<lane_nops[k]; ++n) {
                    float &p_penalty = penalty[lops[n]/2];
                    if (lops[n]&1) ++p_penalty; else if (p_penalty) --p_penalty;
                  }
                }
            }
          } else // openfx-gmic patch (issue #396): CImg's code
PROP

awk -v begin="$begin" -v end="$end" -v two="$two" -v init="$init" -v prop="$prop" \
    -v decl="$f.decl" -v icode="$f.init" -v pcode="$f.prop" '
function cat(file,  l) { while ((getline l < file) > 0) print l; close(file) }
{ t = $0; gsub(/^[ \t]+|[ \t]+$/, "", t) }
t == begin { in_fn = 1 }
in_fn && t == two { in_2d = 1; print; cat(decl); next }
in_2d && t == init { cat(icode); next }
in_2d && t == prop { cat(pcode) }
in_fn && t == end { in_fn = in_2d = 0 }
{ print }' "$f" > "$f.patched" || fail "the code to patch is not as expected"
rm -f "$f.decl" "$f.init" "$f.prop"

set -- `counts "$f.patched"`
[ "$*" = "1 1 0 1 $npatched" ] || fail "the patch did not apply ($*)"
mv "$f.patched" "$f"
echo "$f: patched for 2D patch matching in a grid of tiles (issue #396)"
