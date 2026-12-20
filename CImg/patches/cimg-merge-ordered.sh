#!/bin/sh
# Patch CImg.h, extracted from the G'MIC sources, so that the math parser's merge() of
# inter-thread variables (e.g. 'eval' with "end(merge(C,+))", as in covariance_vectors, which
# transfer_pca and Stylize use) gives the same result at each run, and, in chunks, whatever the
# number of OpenMP threads, with or without OpenMP. Usage: cimg-merge-ordered.sh <CImg.h>
# https://github.com/NatronGitHub/openfx-gmic/issues/405
# https://github.com/NatronGitHub/openfx-gmic/issues/409
# https://github.com/NatronGitHub/openfx-gmic/issues/425
# Upstream: https://github.com/GreycLab/CImg/issues/519 (thread order),
# https://github.com/GreycLab/CImg/issues/518 (fixed chunks). Remove this patch once CImg has both.
#
# A parallel evaluation (fill, eval) gives each thread its own copy of the variables and its part
# of the image (static schedule), and merges the copies into the first thread's at the end, in a
# critical section: in the order in which the threads arrive. Floating point additions are not
# associative, so that a sum merged with '+' differed in its last bits at each run (#405), and
# the parts, so the sums, changed with the number of threads (#409): Stylize gave a slightly
# different image at each render, and another one for each number of threads.
#
# After the patch, the threads merge in the order of their thread numbers (one barrier per thread,
# after the evaluation, when the expression has variables to merge): the result is the same at each
# run, for a given number of threads (#405). And when cimg_mp_chunks_on(mp) is true (by default,
# always; G'MIC's gmic.h defines it with patches/gmic-matchpatch-grid.sh), an evaluation that merges
# variables runs as if by K threads, whatever the number of OpenMP threads (#409), with K = min(64,
# number of pixels (points for eval on a set of points), 2^24 / number of merged values, so that the
# merged values of the chunks take at most 128 MB): the pixels, in memory order, are split into K
# chunks of consecutive pixels, which the threads share as CImg shares the pixels, with a static
# schedule (thread 0 runs the first chunks); 't' keeps the number of the thread that runs the chunk.
# Each chunk starts from the state that a thread's copy starts from, with its own random generator
# (the parser's, plus (chunk number + 1) times 2^64 / golden ratio, as the tiles of
# cimg-patchmatch-grid.sh), and runs begin_t() and end_t(): they run once per chunk. Once all chunks
# are done, the first thread takes the state of chunk 0, and merges the merged variables of the
# other chunks into it in chunk order, with merge() and each variable's operator: every operator
# keeps the meaning it has in CImg run with K threads. So a merged variable's start value counts
# once per chunk, '=' keeps the value of the last chunk, and a variable that is not merged has in
# end() its value at the end of chunk 0. The result depends on the image size, not on the number of
# threads, unless the expression reads 't'; machines with more than 64 threads use at most 64 for
# such evaluations, and the 128 MB also limit the threads when the merged variables are large (a
# merged vector of 8M values gets 2 chunks, so at most 2 threads; from 16.7M values the evaluation
# runs on one thread). After an abort or an error, the remaining chunks are skipped, and after an error
# nothing is merged. The chunks cost a few percent in some evaluations (they reset the variables of
# the thread at each chunk): hence the switch. Evaluations without merge() are unchanged.
#
# A build without OpenMP runs the same chunks, one after the other, as one OpenMP thread does
# (#425): eval() on a set of points, and fill() where CImg's default (adaptive) OpenMP mode would
# run the expression in parallel ('*' or ':' expressions, or large enough parallelizable ones).
# Without the chunks, such a build evaluated merge() expressions as one thread, and gave another
# result than the builds with OpenMP (e.g. 1 instead of 64 for "*begin(S=1);end(merge(S,+))").
#
# Running it again on a patched file does nothing. The script fails in any other case: the code
# not found as expected (e.g. after a GMICVER bump: then check what upstream changed, and update or
# remove this patch), or CRLF line endings. Only POSIX sh and awk are used, for Linux, macOS and
# MSYS2.
set -e
f="$1"
tag="// openfx-gmic patch (issues #405, #409, #425)"
npatched=24

fail() {
  echo "Error: $f: $1" >&2
  echo "Error: the CImg sources changed: update or remove patches/cimg-merge-ordered.sh (openfx-gmic issues #405, #409, #425)" >&2
  rm -f "$f.patched" "$f.chunks"
  exit 1
}

# tagged <file>: the number of patched lines
tagged() { awk -v tag="$tag" 'index($0, tag) { n++ } END { print n + 0 }' "$1"; }

case "$f" in
  *CImg.h) ;;
  *) echo "Error: $0: unexpected file '$f'" >&2; exit 1;;
esac
[ -f "$f" ] || fail "file not found"
cr=`printf '\r'`
if awk -v cr="$cr" 'index($0, cr) { found = 1; exit } END { exit !found }' "$f"; then
  fail "CRLF line endings are not supported (extract CImg.h with LF line endings)"
fi

n=`tagged "$f"`
if [ "$n" = $npatched ]; then
  echo "$f: inter-thread merges already in thread order or in fixed chunks (issues #405, #409, #425)"
  exit 0
fi
[ "$n" = 0 ] || fail "partly patched ($n of $npatched patched lines)"

cat > "$f.chunks" <<'CHUNKS'
    // cimg_mp_chunks_on(mp): whether a parallel evaluation that merges variables runs in chunks
    // (below), or its threads merge in thread order (openfx-gmic patch, issues #405, #409).
    // When it is true, a parallel evaluation that merges variables (merge()) runs in fixed chunks,
    // as if by K threads, and merges them in chunk order (openfx-gmic patch, issue #409), so that
    // its result does not depend on the number of threads. K = min(64, number of items, 2^24 /
    // number of merged values): the items (pixels, or points for eval()) are numbered in memory
    // order and split into K ranges of consecutive items. The threads take the chunks in a fixed
    // (static) schedule, so that thread 0 runs the first ones, and 't' keeps the thread number.
    // Each chunk starts from the state of a fresh thread copy, with its own random generator, and
    // runs begin_t(), its items and end_t(); thread 0 then takes the state of chunk 0, and merges
    // the merged variables of chunks 1..K-1 into it in chunk order, with merge(). Used in a
    // parallel region where 'mp' is the parser of thread 0 and 'lmp' the one of the current thread,
    // or, without OpenMP, in a sequential evaluation where 'lmp' is 'mp', which runs the chunks one
    // after the other as one OpenMP thread does, so that it gives the same result (issue #425).
    // The shared _cimg_mp_cbuf, _cimg_mp_cmem0, _cimg_mp_cmem and _cimg_mp_crng are declared before
    // (the merged values of the chunks, the start state, chunk 0's state), with _cimg_mp_chunked
    // (whether to run in chunks): _cimg_mp_chunks_begin(number of items,try) is followed by the
    // body of a chunk, which evaluates items _o0 to _o1 - 1 with 'lmp', then by
    // _cimg_mp_chunks_end(type of the parser,catch,condition of the merge). 'try' and 'catch' wrap
    // each chunk (a chunk is skipped after an abort or an error).
#ifndef cimg_mp_chunks_on
#define cimg_mp_chunks_on(mp) true
#endif
#define _cimg_mp_chunks_none
    // Thread 0 merges the chunks: an explicit test, as 'omp master' is deprecated since OpenMP 5.1
    // and its replacement 'masked' is not in MSVC's OpenMP 2.0. It must be thread 0 ('single'
    // could pick another one): the parser copy '_acc(mp)' takes the number of its thread.
#if cimg_use_openmp!=0
#define _cimg_mp_thread0 (omp_get_thread_num()==0)
#else
#define _cimg_mp_thread0 true
#endif
#define _cimg_mp_chunks_begin(_n,_try) \
  const cimg_uint64 _cn = (cimg_uint64)(_n); \
  unsigned int _nm = 0; \
  cimg_forY(mp.memmerge,_m) { const unsigned int _s = (unsigned int)mp.memmerge(1,_m); _nm+=_s?_s:1; } \
  const int _nc = (int)std::min(std::min(_cn,(cimg_uint64)64), \
                                std::max((cimg_uint64)1,((cimg_uint64)1<<24)/std::max(_nm,1U))); \
  const double _tid = lmp.mem[_cimg_mp_slot_t]; \
  const cimg_uint64 _rng0 = mp.rng; \
  cimg_pragma_openmp(single) { \
    _cimg_mp_cbuf.assign(std::max(_nm,1U),std::max(_nc,1),1,1,0); \
    _cimg_mp_cmem0.assign(mp.mem); \
    _cimg_mp_cmem.assign(mp.mem); \
    _cimg_mp_crng = _rng0; \
  } \
  bool _fresh = true; \
  cimg_pragma_openmp(for schedule(static)) \
  for (int _k = 0; _k<_nc; ++_k) _try { \
    if (!_fresh) std::memcpy(lmp.mem._data,_cimg_mp_cmem0._data,_cimg_mp_cmem0.size()*sizeof(double)); \
    _fresh = false; \
    lmp.mem[_cimg_mp_slot_t] = _tid; \
    lmp.rng = _rng0 + (cimg_uint64)(_k + 1)*(((cimg_uint64)0x9E3779B9UL)<<32 | 0x7F4A7C15UL); \
    lmp.begin_t(); \
    const cimg_uint64 _o0 = _cn*_k/_nc, _o1 = _cn*(_k + 1)/_nc;

#define _cimg_mp_chunks_end(_parser_type,_catch,_ok) \
    lmp.end_t(); \
    double *_pb = _cimg_mp_cbuf.data(0,_k); \
    cimg_forY(mp.memmerge,_m) { \
      const unsigned int _pos = (unsigned int)mp.memmerge(0,_m), _s = (unsigned int)mp.memmerge(1,_m); \
      if (_s) { std::memcpy(_pb,lmp.mem._data + _pos + 1,_s*sizeof(double)); _pb+=_s; } \
      else *(_pb++) = lmp.mem[_pos]; \
    } \
    if (!_k) { std::memcpy(_cimg_mp_cmem._data,lmp.mem._data,_cimg_mp_cmem.size()*sizeof(double)); _cimg_mp_crng = lmp.rng; } \
  } _catch \
  if (_cimg_mp_thread0) { \
    std::memcpy(mp.mem._data,_cimg_mp_cmem._data,_cimg_mp_cmem.size()*sizeof(double)); \
    mp.rng = _cimg_mp_crng; \
    if ((_ok) && _nc>1) { \
      _parser_type _acc(mp); \
      for (int _k = 1; _k<_nc; ++_k) { \
        const double *_pb = _cimg_mp_cbuf.data(0,_k); \
        cimg_forY(mp.memmerge,_m) { \
          const unsigned int _pos = (unsigned int)mp.memmerge(0,_m), _s = (unsigned int)mp.memmerge(1,_m); \
          if (_s) { std::memcpy(_acc.mem._data + _pos + 1,_pb,_s*sizeof(double)); _pb+=_s; } \
          else _acc.mem[_pos] = *(_pb++); \
        } \
        _acc.merge(mp); \
      } \
      _acc.rng = mp.rng; \
    } \
  } \
  cimg_pragma_openmp(barrier)

    // The chunks of eval() on a set of points, and of fill() with a vector or a scalar expression,
    // shared by the parallel and sequential paths. Without OpenMP, fill() takes the parallel path's
    // chunks where CImg's default (adaptive) OpenMP mode would run it in parallel, when it merges
    // variables in chunks (_cimg_mp_openmp_if; openfx-gmic patch, issue #425). With OpenMP,
    // cimg::openmp_mode(0) skips the chunks and mode 1 chunks small fills too; without, a build
    // acts as mode 2, the default, which neither gmic.cpp nor the plug-ins change. The "(true) &&
    // _nc>1" of _cimg_mp_chunks_eval is MSVC's warning C4127 only at /W4, which no build uses.
#if cimg_use_openmp!=0
#define _cimg_mp_openmp_if(cond) cimg_openmp_if(cond)
#else
#define _cimg_mp_openmp_if(cond) if (_cimg_mp_chunked && (cond))
#endif
#define _cimg_mp_chunks_eval \
  _cimg_mp_chunks_begin(res.height(),_cimg_mp_chunks_none) { \
    for (cimg_uint64 _o = _o0; _o<_o1; ++_o) { \
      const unsigned int i4 = 4*(unsigned int)_o; \
      res[(unsigned int)_o] = lmp((double)xyzc[i4],(double)xyzc[i4 + 1],(double)xyzc[i4 + 2], \
                                  (double)xyzc[i4 + 3]); \
    } \
  } _cimg_mp_chunks_end(_cimg_math_parser,_cimg_mp_chunks_none,true)
#define _cimg_mp_chunks_fill_vector \
  _cimg_mp_chunks_begin((cimg_uint64)_width*_height*_depth,_cimg_abort_try_openmp) { \
    int x = (int)(_o0%_width), y = (int)((_o0/_width)%_height), \
      z = (int)(_o0/((cimg_uint64)_width*_height)); \
    CImg<doubleT> res(1,mode&4?0:lmp.result_dim); \
    for (cimg_uint64 _o = _o0; _o<_o1; ) { \
      cimg_abort_test; \
      const int _x0 = x, _x1 = (int)std::min((cimg_uint64)_width,(cimg_uint64)x + (_o1 - _o)); \
      if (mode&4) for ( ; x<_x1; ++x) lmp(x,y,z,0); \
      else { \
        T *_ptrd = data(x,y,z,0); \
        for ( ; x<_x1; ++x) { \
          lmp(x,y,z,0,res._data); \
          const double *const ptrs = res._data; \
          for (unsigned int n = 0; n<N; ++n) _ptrd[n*whd] = (T)ptrs[n]; \
          ++_ptrd; \
        } \
      } \
      _o+=(cimg_uint64)(_x1 - _x0); x = 0; \
      if (++y==height()) { y = 0; ++z; } \
    } \
  } _cimg_mp_chunks_end(_cimg_math_parser_t,_cimg_abort_catch_openmp _cimg_abort_catch_fill_openmp, \
                        !is_error_expr)
#define _cimg_mp_chunks_fill_scalar \
  _cimg_mp_chunks_begin((cimg_uint64)_width*_height*_depth*_spectrum,_cimg_abort_try_openmp) { \
    const cimg_uint64 _q = _o0/_width; \
    int x = (int)(_o0%_width), y = (int)(_q%_height), z = (int)((_q/_height)%_depth), \
      c = (int)(_q/((cimg_uint64)_height*_depth)); \
    for (cimg_uint64 _o = _o0; _o<_o1; ) { \
      cimg_abort_test; \
      const int _x0 = x, _x1 = (int)std::min((cimg_uint64)_width,(cimg_uint64)x + (_o1 - _o)); \
      if (mode&4) for ( ; x<_x1; ++x) lmp(x,y,z,c); \
      else { T *_ptrd = data(x,y,z,c); for ( ; x<_x1; ++x) *(_ptrd++) = (T)lmp(x,y,z,c); } \
      _o+=(cimg_uint64)(_x1 - _x0); x = 0; \
      if (++y==height()) { y = 0; if (++z==depth()) { z = 0; ++c; } } \
    } \
  } _cimg_mp_chunks_end(_cimg_math_parser_t,_cimg_abort_catch_openmp _cimg_abort_catch_fill_openmp, \
                        !is_error_expr)

CHUNKS

awk -v tag="$tag" -v chunks="$f.chunks" '
function trim(s) { gsub(/^[ \t]+|[ \t]+$/, "", s); return s }
function indent(s) { sub(/[^ \t].*$/, "", s); return s }
{ L[++n] = $0; T[n] = trim($0) }
END {
  merge = "cimg_pragma_openmp(barrier) cimg_pragma_openmp(critical) { lmp.merge(mp); }"
  sig = "CImg<doubleT> _eval(CImg<T> *const output, const char *const expression, const CImg<t>& xyzc,"
  evalmp = "_cimg_math_parser mp(expression,\"eval\",*this,output,list_images,false);"
  vec = "if (M2==_width) { _cimg_fill_openmp_vector(YZ,y,z,X,x,0,y,z,1) }"
  sca = "if (M2==_width) { _cimg_fill_openmp_scalar(YZC,y,z,c,X,x,0,y,z,c,1) }"
  # the decision, before the parallel region and the sequential path (the same for all threads)
  vars = "const bool _cimg_mp_chunked = !mp.memmerge.is_empty() && cimg_mp_chunks_on(mp); " tag "\n" \
         "CImg<doubleT> _cimg_mp_cbuf, _cimg_mp_cmem0, _cimg_mp_cmem; cimg_uint64 _cimg_mp_crng = 0; " tag
  nm = nb = ne = ns = nc = nv = nt = nq = nf = 0
  for (i = 1; i <= n; i++) {
    if (T[i] == merge) {
      nm++
      R[i] = indent(L[i]) "cimg_pragma_openmp(barrier) if (!_cimg_mp_chunked && mp.memmerge) " \
        "for (int _k = 1; _k<omp_get_num_threads(); ++_k) { if (omp_get_thread_num()==_k) lmp.merge(mp); " \
        "cimg_pragma_openmp(barrier) } " tag ": in thread order, or by _cimg_mp_chunks_end"
      # the end of the parallel path of fill(): its chunks without OpenMP
      if (fill != "" && T[i + 1] == "}" && T[i + 2] == "if (&lmp!=&mp) delete &lmp;" && T[i + 3] == "}" &&
          T[i + 4] == "#endif") {
        nf++; d = indent(L[i + 3])
        P[i + 4] = "#else " tag "\n" d "{ _cimg_math_parser_t &lmp = mp; _cimg_mp_chunks_fill_" fill " } " tag "\n"
        fill = ""
      }
    }
    else if (T[i] == "lmp.begin_t();") { nb++; R[i] = indent(L[i]) "if (!_cimg_mp_chunked) lmp.begin_t(); " tag }
    else if (T[i] == "lmp.end_t();" && T[i + 1] == merge) { ne++; R[i] = indent(L[i]) "if (!_cimg_mp_chunked) lmp.end_t(); " tag }
    else if (T[i] == evalmp) { nt++; d = indent(L[i]); A[i] = d vars; gsub(/\n/, "\n" d, A[i]) }
    else if (T[i] == "bool is_parallelizable = false;" && index(T[i + 1], "cimg_openmp_if(*expression==") == 1 &&
             T[i + 2] == "(M2>=2 || M1>=4096) && M1*M2>=32))" && T[i + 3] == "is_parallelizable = true;") {
      nt++; d = indent(L[i]); P[i] = d vars; gsub(/\n/, "\n" d, P[i]); P[i] = P[i] "\n"
      R[i + 1] = L[i + 1]; sub(/cimg_openmp_if\(/, "_cimg_mp_openmp_if(", R[i + 1]); R[i + 1] = R[i + 1] " " tag
    }
    else if (T[i] == "#else" && T[i + 1] == "mp.begin_t();" && T[i + 2] == "const t *ps = xyzc._data;") {
      # the sequential eval() on a set of points: its chunks
      for (k = i + 3; k < i + 10 && k < n && T[k] != "mp.end_t();"; k++) ;
      if (T[k] == "mp.end_t();" && T[k + 1] == "#endif") {
        nq++; d = indent(L[i + 1])
        P[i + 1] = d "if (_cimg_mp_chunked) { _cimg_math_parser &lmp = mp; _cimg_mp_chunks_eval } else { " tag "\n"
        A[k] = d "} " tag
      }
    }
    else if (T[i] == sig && T[i - 1] == "template<typename t>") {
      ns++
      while ((getline line < chunks) > 0) P[i - 1] = P[i - 1] line "\n"
      # the parallel loop of eval() on a set of points
      for (j = i; j <= n && T[j] != merge; j++)
        if (T[j] == "cimg_pragma_openmp(for)" && T[j + 1] == "for (int i = 0; i<res.height(); ++i) {") {
          for (k = j + 2; k <= n && T[k] != "res[i] = lmp(x,y,z,c);"; k++) ;
          if (T[k + 1] != "}") break
          d = indent(L[j])
          P[j] = d "if (_cimg_mp_chunked) { _cimg_mp_chunks_eval } else { " tag "\n"
          A[k + 1] = d "} " tag
          nc++
          break
        }
    }
    else if (T[i] == vec || T[i] == sca) {
      nv++; d = indent(L[i]); fill = (T[i] == vec) ? "vector" : "scalar"
      P[i] = d "if (_cimg_mp_chunked) { _cimg_mp_chunks_fill_" fill " } " tag "\n"
      R[i] = d "else " T[i]
    }
  }
  if (nm != 3 || nb != 3 || ne != 3 || nt != 2 || ns != 1 || nc != 1 || nv != 2 || nq != 1 || nf != 2) {
    print "found " nm " merges, " nb " begin_t, " ne " end_t, " nt " decisions, " ns " eval() signatures, " \
      nc " eval() loops, " nv " fill() loops, " nq " sequential eval(), " nf " sequential fill()" > "/dev/stderr"
    exit 1
  }
  for (i = 1; i <= n; i++) {
    if (i in P) printf "%s", P[i]
    print ((i in R) ? R[i] : L[i])
    if (i in A) print A[i]
  }
}' "$f" > "$f.patched" || fail "the code to patch is not as expected (3 merges, begin_t and end_t, the loops of eval() and fill(), with or without OpenMP)"
rm -f "$f.chunks"

n=`tagged "$f.patched"`
[ "$n" = $npatched ] || fail "the patch did not apply ($n patched lines instead of $npatched)"
mv "$f.patched" "$f"
echo "$f: patched so that the inter-thread merges are done in thread order, or in fixed chunks (issues #405, #409, #425)"
